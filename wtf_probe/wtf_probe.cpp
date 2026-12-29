// WTFProbe (Stage 1B): Classic Mac OS 9 probe verifying WebKit 2.44.4
// Source/WTF (libWTF.a) + ICU4C 74.2 big-endian icudt74b.dat loaded into TempMem.
//
// Pull results remotely from any machine on the LAN:
//   curl http://<mac-ip>:8080/log
//   curl http://<mac-ip>:8080/status
//   curl http://<mac-ip>:8080/quit

#include <config.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <vector>

#include <os9_compat.h>
#include <os9_http_log.h>
#include <sys/mman.h>

#include <unicode/ucnv.h>
#include <unicode/udata.h>
#include <unicode/ustring.h>
#include <unicode/utypes.h>

#include <wtf/Condition.h>
#include <wtf/CryptographicallyRandomNumber.h>
#include <wtf/Lock.h>
#include <wtf/MainThread.h>
#include <wtf/MonotonicTime.h>
#include <wtf/RunLoop.h>
#include <wtf/StackBounds.h>
#include <wtf/Threading.h>
#include <wtf/URL.h>
#include <wtf/URLParser.h>
#include <wtf/WallTime.h>
#include <wtf/text/AtomString.h>
#include <wtf/text/Base64.h>
#include <wtf/text/StringBuilder.h>
#include <wtf/text/WTFString.h>

#include <Multiverse.h>

namespace {

constexpr uint16_t kHttpPort = 8080;

struct ProbeUI {
    WindowPtr win = nullptr;
    Os9HttpLogServer *http = nullptr;
    std::vector<std::string> lines;
    int passed = 0;
    int failed = 0;
    FILE *log = nullptr;
};

static ProbeUI *g_probe_ui = nullptr;

void ui_redraw(ProbeUI &ui);
void ui_line(ProbeUI &ui, const std::string &line);
void ui_serve_loop(ProbeUI &ui);

void on_wtf_crash(const char *msg)
{
    if (g_probe_ui) {
        ui_line(*g_probe_ui, std::string("WTF CRASH: ") + (msg ? msg : "(null)"));
        if (g_probe_ui->http) {
            os9_http_log_set_status(g_probe_ui->http, 1, g_probe_ui->passed, g_probe_ui->failed + 1, 1);
        }
        if (g_probe_ui->log) {
            std::fflush(g_probe_ui->log);
        }
        ui_serve_loop(*g_probe_ui);
        if (g_probe_ui->http) {
            os9_http_log_stop(g_probe_ui->http);
        }
    }
    ExitToShell();
}

void ui_step(ProbeUI &ui, const char *step)
{
    ui_line(ui, std::string("... ") + step);
    EventRecord ev;
    if (WaitNextEvent(everyEvent, &ev, 0, nullptr) && ev.what == updateEvt) {
        WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
        BeginUpdate(w);
        if (w == ui.win) ui_redraw(ui);
        EndUpdate(w);
    }
}

void ui_redraw(ProbeUI &ui)
{
    if (!ui.win) return;
    SetPort(ui.win);
    Rect bounds = ui.win->portRect;
    EraseRect(&bounds);
    TextFont(4);
    TextSize(9);
    constexpr size_t kMaxVisible = 31;
    size_t start = ui.lines.size() > kMaxVisible ? (ui.lines.size() - kMaxVisible) : 0;
    short y = 14;
    for (size_t i = start; i < ui.lines.size(); ++i) {
        const auto &line = ui.lines[i];
        MoveTo(8, y);
        DrawText(const_cast<char *>(line.data()), 0, static_cast<short>(line.size()));
        y += 12;
    }
}

void ui_line(ProbeUI &ui, const std::string &line)
{
    if (ui.log) {
        std::fprintf(ui.log, "%s\n", line.c_str());
        std::fflush(ui.log);
    }
    if (ui.http) {
        os9_http_log_append(ui.http, line.c_str());
        os9_http_log_poll(ui.http);
    }
    ui.lines.push_back(line);
    if (!ui.win) return;
    if (ui.lines.size() > 31) {
        ui_redraw(ui);
        return;
    }
    SetPort(ui.win);
    TextFont(4);
    TextSize(9);
    short y = static_cast<short>(14 + (ui.lines.size() - 1) * 12);
    MoveTo(8, y);
    DrawText(const_cast<char *>(line.data()), 0, static_cast<short>(line.size()));
}

void ui_check(ProbeUI &ui, const char *name, bool ok, const std::string &detail = "")
{
    if (ok) ++ui.passed;
    else ++ui.failed;
    std::string msg = std::string(ok ? "PASS " : "FAIL ") + name;
    if (!detail.empty()) msg += " (" + detail + ")";
    ui_line(ui, msg);
    if (ui.http) {
        os9_http_log_set_status(ui.http, 1, ui.passed, ui.failed, 0);
    }
}

// Loads big-endian icudt74b.dat into Mac OS 9 Temporary Memory via mmap()
// and registers it with udata_setCommonData().
bool load_icu_data_into_tempmem(std::string &detail)
{
    static void *s_icu_buf = nullptr;
    FILE *fp = std::fopen("icudt74b.dat", "rb");
    if (!fp) fp = std::fopen(":icudt74b.dat", "rb");
    if (!fp) {
        detail = "icudt74b.dat not found next to WTFProbe";
        return false;
    }
    std::fseek(fp, 0, SEEK_END);
    long sz = std::ftell(fp);
    std::fseek(fp, 0, SEEK_SET);
    if (sz <= 0) {
        std::fclose(fp);
        detail = "invalid file size";
        return false;
    }
    s_icu_buf = mmap(nullptr, static_cast<size_t>(sz), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (s_icu_buf == MAP_FAILED) {
        std::fclose(fp);
        detail = "TempMem mmap failed";
        return false;
    }
    size_t total = static_cast<size_t>(sz);
    size_t got = 0;
    uint8_t *dst = static_cast<uint8_t *>(s_icu_buf);
    while (got < total) {
        size_t chunk = (total - got) > (512u * 1024u) ? (512u * 1024u) : (total - got);
        size_t n = std::fread(dst + got, 1, chunk, fp);
        if (n == 0) break;
        got += n;
        if (g_probe_ui && g_probe_ui->http) os9_http_log_poll(g_probe_ui->http);
    }
    std::fclose(fp);
    if (got != total) {
        detail = "short read";
        return false;
    }
    UErrorCode err = U_ZERO_ERROR;
    udata_setCommonData(s_icu_buf, &err);
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%ld KB, err=%d", sz / 1024, static_cast<int>(err));
    detail = buf;
    return U_SUCCESS(err);
}

void ui_serve_loop(ProbeUI &ui)
{
    EventRecord ev;
    for (;;) {
        if (ui.http) {
            os9_http_log_poll(ui.http);
            if (os9_http_log_quit_requested(ui.http)) break;
        }
        if (WaitNextEvent(everyEvent, &ev, 2, nullptr)) {
            if (ev.what == mouseDown || ev.what == keyDown) break;
            if (ev.what == updateEvt) {
                WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
                BeginUpdate(w);
                if (w == ui.win) ui_redraw(ui);
                EndUpdate(w);
            }
        }
    }
}

} // namespace

int main()
{
    SetApplLimit(GetApplLimit() - 1024 * 1024);
    MaxApplZone();
    os9_refresh_main_stack_bounds();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(nullptr);
    InitCursor();

    ProbeUI ui;
    g_probe_ui = &ui;
    os9_wtf_set_crash_handler(on_wtf_crash);
    ui.log = std::fopen("WTFProbe.log", "w");
    ui.http = os9_http_log_start(kHttpPort);

    Rect wr = {40, 20, 440, 620};
    ui.win = NewCWindow(nullptr, &wr,
                        reinterpret_cast<ConstStr255Param>("\pChromilla Stage 1B WTFProbe"),
                        true, documentProc, reinterpret_cast<WindowPtr>(-1), false, 0);
    if (ui.win) {
        SetPort(ui.win);
        TextFont(4);
        TextSize(9);
    }

    if (ui.http) {
        unsigned long t0 = static_cast<unsigned long>(TickCount());
        while (os9_http_log_ready(ui.http) == 0 &&
               (static_cast<unsigned long>(TickCount()) - t0) < 90u) {
            os9_http_log_poll(ui.http);
            EventRecord ev;
            WaitNextEvent(everyEvent, &ev, 1, nullptr);
        }
    }

    char buf[200];
    std::snprintf(buf, sizeof(buf),
                  "Chromilla Stage 1B WTFProbe (WebKit 2.44.4, GCC %d.%d.%d)",
                  __GNUC__, __GNUC_MINOR__, __GNUC_PATCHLEVEL__);
    ui_line(ui, buf);
    std::snprintf(buf, sizeof(buf),
                  "App heap free: %ld KB | TempMem free: %lu KB | Stack: %ld KB",
                  static_cast<long>(FreeMem() / 1024),
                  static_cast<unsigned long>(os9_free_temp_mem() / 1024),
                  static_cast<long>(StackSpace() / 1024));
    ui_line(ui, buf);

    // 1. Load big-endian ICU data into TempMem
    ui_step(ui, "step 1: loading icudt74b.dat into TempMem");
    std::string icu_detail;
    bool icu_data_ok = load_icu_data_into_tempmem(icu_detail);
    ui_check(ui, "icu74b-tempmem-load", icu_data_ok, icu_detail);

    // 2. ICU UTF-8 <-> UTF-16BE conversion + Unicode case folding via icudt74b.dat
    ui_step(ui, "step 2: ICU UTF-8/UTF-16BE + case folding");
    bool icu_conv_ok = false;
    std::string conv_detail;
    {
        const char utf8_in[] = "Chromilla \xC3\xA9\xC3\xA0 WebKit";
        UChar u16[64] = {};
        UChar u16_up[64] = {};
        char utf8_out[96] = {};
        char utf8_up[96] = {};
        int32_t u16_len = 0, up_len = 0, out_len = 0, up_out_len = 0;
        UErrorCode e1 = U_ZERO_ERROR, e2 = U_ZERO_ERROR, e3 = U_ZERO_ERROR, e4 = U_ZERO_ERROR;
        u_strFromUTF8(u16, 64, &u16_len, utf8_in, -1, &e1);
        u_strToUTF8(utf8_out, 96, &out_len, u16, u16_len, &e2);
        up_len = u_strToUpper(u16_up, 64, u16, u16_len, "en_US", &e3);
        u_strToUTF8(utf8_up, 96, &up_out_len, u16_up, up_len, &e4);
        icu_conv_ok = U_SUCCESS(e1) && U_SUCCESS(e2) && U_SUCCESS(e3) && U_SUCCESS(e4) &&
                      (std::strcmp(utf8_out, utf8_in) == 0) &&
                      (std::strncmp(utf8_up, "CHROMILLA", 9) == 0);
        std::snprintf(buf, sizeof(buf), "u16=%d up=%s", static_cast<int>(u16_len), utf8_up);
        conv_detail = buf;
    }
    ui_check(ui, "icu-utf8-utf16be-case", icu_conv_ok, conv_detail);

    // 3. Initialize WTF threading + main thread + run loop
    ui_step(ui, "step 3: WTF::initialize + initializeMainThread");
    WTF::initialize();
    WTF::initializeMainThread();

    // 4. WTF::String + StringBuilder + Base64
    ui_step(ui, "step 4: WTF::String/StringBuilder/Base64");
    bool str_ok = false;
    {
        WTF::String s = WTF::String::fromUTF8("Hello, Mac OS 9!");
        WTF::StringBuilder sb;
        sb.append(s);
        sb.append(" [WTF 2.44.4]"_s);
        WTF::String built = sb.toString();
        auto built_utf8 = built.utf8();
        auto b64 = WTF::base64EncodeToString(
            std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(built_utf8.data()), built_utf8.length()));
        str_ok = (built == "Hello, Mac OS 9! [WTF 2.44.4]"_s) &&
                 !b64.isEmpty() &&
                 (s.convertToASCIILowercase() == "hello, mac os 9!"_s);
    }
    ui_check(ui, "wtf-string-builder-base64", str_ok);

    // 5. WTF::AtomString interning identity
    bool atom_ok = false;
    {
        WTF::AtomString a1("webkit-os9"_s);
        WTF::AtomString a2(WTF::String::fromUTF8("webkit-os9"));
        WTF::AtomString a3("other"_s);
        atom_ok = (a1.impl() == a2.impl()) && (a1.impl() != a3.impl());
    }
    ui_check(ui, "wtf-atomstring-intern", atom_ok);

    // 6. WTF::URL / URLParser
    ui_step(ui, "step 6: WTF::URLParser");
    bool url_ok = false;
    std::string url_detail;
    {
        WTF::URL url("https://user:pass@example.com:8443/path/page.html?q=mac+os9#top"_s);
        url_ok = url.isValid() &&
                 url.protocolIs("https"_s) &&
                 (url.host() == "example.com"_s) &&
                 (url.port() == 8443) &&
                 (url.path() == "/path/page.html"_s) &&
                 (url.query() == "q=mac+os9"_s) &&
                 (url.fragmentIdentifier() == "top"_s);
        url_detail = std::string(url.host().utf8().data()) + ":" +
                     std::to_string(url.port().value_or(0));
    }
    ui_check(ui, "wtf-url-parser", url_ok, url_detail);

    // 7. WTF::RunLoop dispatch (generic RunLoop)
    ui_step(ui, "step 7: WTF::RunLoop dispatch");
    bool rl_ok = false;
    {
        int dispatched = 0;
        auto &rl = WTF::RunLoop::current();
        rl.dispatch([&] {
            dispatched = 1;
            rl.stop();
        });
        rl.run();
        rl_ok = (dispatched == 1);
    }
    ui_check(ui, "wtf-runloop-dispatch", rl_ok);

    // 8. WTF::Lock + WTF::Condition + Thread::create + StackBounds
    ui_step(ui, "step 8: WTF::Lock/Condition/Thread::create");
    bool sync_ok = false;
    std::string sync_detail;
    {
        WTF::Lock lock;
        WTF::Condition cond;
        bool ready = false;
        int value = 0;
        bool worker_stack_ok = false;
        auto thread = WTF::Thread::create("wtf-worker"_s, [&] {
            auto sb = WTF::StackBounds::currentThreadStackBounds();
            volatile char sp_var = 0;
            worker_stack_ok = (sb.origin() > sb.end()) &&
                              (&sp_var <= static_cast<char *>(sb.origin())) &&
                              (&sp_var >= static_cast<char *>(sb.end()));
            WTF::Locker locker(lock);
            value = 42;
            ready = true;
            cond.notifyOne();
        });
        {
            WTF::Locker locker(lock);
            cond.wait(lock, [&] { return ready; });
        }
        thread->waitForCompletion();
        sync_ok = (value == 42) && worker_stack_ok;
        std::snprintf(buf, sizeof(buf), "val=%d wstack=%d", value, worker_stack_ok ? 1 : 0);
        sync_detail = buf;
    }
    ui_check(ui, "wtf-lock-cond-thread-stack", sync_ok, sync_detail);

    // 9. WTF clocks & cryptographicallyRandomNumber()
    bool time_rng_ok = false;
    {
        auto w0 = WTF::WallTime::now();
        auto m0 = WTF::MonotonicTime::now();
        uint32_t r1 = WTF::cryptographicallyRandomNumber<unsigned>();
        uint32_t r2 = WTF::cryptographicallyRandomNumber<unsigned>();
        auto m1 = WTF::MonotonicTime::now();
        time_rng_ok = (w0.secondsSinceEpoch().value() > 1000000000.0) &&
                      (m1 >= m0) && (r1 != r2);
    }
    ui_check(ui, "wtf-clocks-csprng", time_rng_ok);

    // 10. Open Transport HTTP log server status
    char ip_str[32] = "0.0.0.0";
    int http_ready = os9_http_log_ready(ui.http);
    if (ui.http) os9_http_log_ip(ui.http, ip_str, sizeof(ip_str));
    std::snprintf(buf, sizeof(buf), "http://%s:%u/log", ip_str, static_cast<unsigned>(kHttpPort));
    ui_check(ui, "os9-ot-http-server", http_ready == 1, buf);

    std::snprintf(buf, sizeof(buf), "Summary: %d passed, %d failed", ui.passed, ui.failed);
    ui_line(ui, "");
    ui_line(ui, buf);

    if (ui.http) os9_http_log_set_status(ui.http, 1, ui.passed, ui.failed, 1);
    if (http_ready == 1) {
        std::snprintf(buf, sizeof(buf), "Serving log: http://%s:%u/log  (or /status, /quit)",
                      ip_str, static_cast<unsigned>(kHttpPort));
        ui_line(ui, buf);
    }
    ui_line(ui, "Click mouse, press key, or GET /quit to exit.");

    if (ui.log) {
        std::fclose(ui.log);
        ui.log = nullptr;
    }
    ui_redraw(ui);
    ui_serve_loop(ui);
    if (ui.http) os9_http_log_stop(ui.http);
    return ui.failed ? 1 : 0;
}
