// WebCoreProbe (Stage 3B): First live WebKit 2.44.4 HTML5 + CSS3 + JavaScript
// page rendered via Cairo ARGB32 -> 32-bit QuickDraw GWorld on Classic Mac OS 9!
//
// Pull results remotely:
//   curl http://<mac-ip>:8080/log
//   curl http://<mac-ip>:8080/status
//   curl http://<mac-ip>:8080/quit

#include "webcore_render.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <os9_compat.h>
#include <os9_http_log.h>
#include <sys/mman.h>

#include <unicode/udata.h>
#include <unicode/utypes.h>

#include <Multiverse.h>

extern "C" void os9_wtf_set_trace_handler(void (*handler)(const char *msg));

namespace {

constexpr uint16_t kHttpPort = 8080;
constexpr int kCanvasW = 600;
constexpr int kCanvasH = 260;
constexpr int kWinW = 600;
constexpr int kWinH = 440;

struct ProbeUI {
    WindowPtr win = nullptr;
    GWorldPtr gworld = nullptr;
    Os9HttpLogServer *http = nullptr;
    std::vector<std::string> lines;
    int passed = 0;
    int failed = 0;
    FILE *log = nullptr;
};

static ProbeUI *g_probe_ui = nullptr;

void ui_blit_gworld(ProbeUI &ui)
{
    if (!ui.win || !ui.gworld)
        return;
    PixMapHandle pm = GetGWorldPixMap(ui.gworld);
    if (!LockPixels(pm))
        return;
    SetPort(ui.win);
    ForeColor(blackColor);
    BackColor(whiteColor);
    Rect src = {0, 0, kCanvasH, kCanvasW};
    Rect dst = {0, 0, kCanvasH, kCanvasW};
    CopyBits(reinterpret_cast<BitMap *>(*pm),
             &ui.win->portBits,
             &src, &dst, srcCopy, nullptr);
    UnlockPixels(pm);
}

void ui_redraw(ProbeUI &ui)
{
    if (!ui.win)
        return;
    SetPort(ui.win);
    if (ui.gworld) {
        ui_blit_gworld(ui);
    } else {
        Rect topRect = {0, 0, kCanvasH, kWinW};
        EraseRect(&topRect);
    }
    Rect textRect = {kCanvasH, 0, kWinH, kWinW};
    EraseRect(&textRect);
    ForeColor(blackColor);
    MoveTo(0, kCanvasH);
    LineTo(kWinW, kCanvasH);
    TextFont(4);
    TextSize(9);
    constexpr size_t kMaxVisible = 14;
    size_t start = ui.lines.size() > kMaxVisible ? (ui.lines.size() - kMaxVisible) : 0;
    short y = static_cast<short>(kCanvasH + 14);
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
        std::fprintf(ui.log, "%s\r", line.c_str());
        std::fflush(ui.log);
    }
    if (ui.http) {
        os9_http_log_append(ui.http, line.c_str());
        os9_http_log_poll(ui.http);
    }
    ui.lines.push_back(line);
    ui_redraw(ui);
}

void ui_pump_events(ProbeUI &ui, int max_iters)
{
    EventRecord ev;
    for (int i = 0; i < max_iters; ++i) {
        if (ui.http)
            os9_http_log_poll(ui.http);
        if (!WaitNextEvent(everyEvent, &ev, 0, nullptr))
            break;
        if (ev.what == updateEvt) {
            WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
            BeginUpdate(w);
            if (w == ui.win)
                ui_redraw(ui);
            EndUpdate(w);
        }
    }
}

void ui_commit_log(ProbeUI &ui)
{
    if (ui.log) {
        std::fflush(ui.log);
        std::fclose(ui.log);
        ui.log = std::fopen("WebCoreProbe.log", "a");
    }
}

void ui_step_cb(const char *step, void *ctx)
{
    auto *ui = static_cast<ProbeUI *>(ctx);
    ui_line(*ui, std::string("... ") + step);
    ui_commit_log(*ui);
    ui_pump_events(*ui, 4);
}

void ui_serve_loop(ProbeUI &ui);

void on_wtf_trace(const char *msg)
{
    if (!g_probe_ui || !msg || !os9_is_main_thread())
        return;
    ui_line(*g_probe_ui, std::string("  [trace] ") + msg);
    ui_commit_log(*g_probe_ui);
    if (g_probe_ui->http)
        os9_http_log_poll(g_probe_ui->http);
}

void on_wtf_crash(const char *msg)
{
    if (!g_probe_ui)
        return;
    ui_line(*g_probe_ui, std::string("WTFCrash: ") + (msg ? msg : "(null)"));
    ui_commit_log(*g_probe_ui);
    if (g_probe_ui->http)
        os9_http_log_set_status(g_probe_ui->http, 3, g_probe_ui->passed, g_probe_ui->failed + 1, 1);
    ui_serve_loop(*g_probe_ui);
}

void ui_check(ProbeUI &ui, const char *name, bool ok, const std::string &detail = "")
{
    if (ok)
        ++ui.passed;
    else
        ++ui.failed;
    std::string msg = std::string(ok ? "PASS " : "FAIL ") + name;
    if (!detail.empty())
        msg += " (" + detail + ")";
    ui_line(ui, msg);
}

void ui_serve_loop(ProbeUI &ui)
{
    EventRecord ev;
    for (;;) {
        if (ui.http) {
            os9_http_log_poll(ui.http);
            if (os9_http_log_quit_requested(ui.http))
                break;
        }
        if (WaitNextEvent(everyEvent, &ev, 4, nullptr)) {
            if (ev.what == mouseDown || ev.what == keyDown)
                break;
            if (ev.what == updateEvt) {
                WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
                BeginUpdate(w);
                if (w == ui.win)
                    ui_redraw(ui);
                EndUpdate(w);
            }
        }
    }
}

bool load_icu_data_into_tempmem(std::string &detail)
{
    static const char *const kPaths[] = {
        "icudt74b.dat",
        ":icudt74b.dat",
        nullptr
    };
    FILE *f = nullptr;
    const char *used = nullptr;
    for (int i = 0; kPaths[i]; ++i) {
        f = std::fopen(kPaths[i], "rb");
        if (f) {
            used = kPaths[i];
            break;
        }
    }
    if (!f) {
        detail = "icudt74b.dat not found in app folder";
        return false;
    }
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (sz <= 0) {
        std::fclose(f);
        detail = "empty icudt74b.dat";
        return false;
    }
    void *buf = mmap(nullptr, static_cast<size_t>(sz), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (buf == MAP_FAILED) {
        std::fclose(f);
        detail = "TempMem mmap failed";
        return false;
    }
    size_t got = std::fread(buf, 1, static_cast<size_t>(sz), f);
    std::fclose(f);
    if (got != static_cast<size_t>(sz)) {
        detail = "short read";
        return false;
    }
    UErrorCode err = U_ZERO_ERROR;
    udata_setCommonData(buf, &err);
    char b[96];
    std::snprintf(b, sizeof(b), "%s %.1f MB err=%d", used, got / (1024.0 * 1024.0), static_cast<int>(err));
    detail = b;
    return U_SUCCESS(err);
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
    os9_wtf_set_trace_handler(on_wtf_trace);
    ui.log = std::fopen("WebCoreProbe.log", "w");
    ui.http = os9_http_log_start(kHttpPort);

    Rect wrect = {48, 32, static_cast<short>(48 + kWinH), static_cast<short>(32 + kWinW)};
    static unsigned char kTitle[] = "\pChromilla Stage 3B — WebCoreProbe (WebKit 2.44.4)";
    ui.win = NewCWindow(nullptr, &wrect, kTitle, true, documentProc,
                        reinterpret_cast<WindowPtr>(-1L), false, 0);
    if (ui.win)
        SetPort(ui.win);

    if (ui.http) {
        unsigned long t0 = static_cast<unsigned long>(TickCount());
        while (os9_http_log_ready(ui.http) == 0 &&
               (static_cast<unsigned long>(TickCount()) - t0) < 90u) {
            os9_http_log_poll(ui.http);
            EventRecord ev;
            if (WaitNextEvent(everyEvent, &ev, 1, nullptr) && ev.what == updateEvt) {
                WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
                BeginUpdate(w);
                if (w == ui.win) ui_redraw(ui);
                EndUpdate(w);
            }
        }
    }

    char buf[192];
    ui_line(ui, "Chromilla Stage 3B: WebCoreProbe (WebKit 2.44.4 HTML5/CSS3/JS -> Cairo)");
    std::snprintf(buf, sizeof(buf), "App heap: %ld KB | TempMem: %lu KB | Stack: %ld KB",
                  static_cast<long>(FreeMem() / 1024),
                  static_cast<unsigned long>(os9_free_temp_mem() / 1024),
                  static_cast<long>(StackSpace() / 1024));
    ui_line(ui, buf);
    ui_commit_log(ui);

    ui_step_cb("step 1: loading icudt74b.dat into TempMem", &ui);
    std::string detail;
    bool icu_ok = load_icu_data_into_tempmem(detail);
    ui_check(ui, "icu74b-tempmem-load", icu_ok, detail);

    // Allocate 32-bit QuickDraw GWorld (0xAARRGGBB on PPC32 BE == Cairo ARGB32)
    Rect gwRect = {0, 0, kCanvasH, kCanvasW};
    QDErr gwErr = NewGWorld(&ui.gworld, 32, &gwRect, nullptr, nullptr, 0);
    bool gw_ok = (gwErr == noErr && ui.gworld != nullptr);
    std::snprintf(buf, sizeof(buf), "%dx%d 32-bit GWorld err=%d", kCanvasW, kCanvasH, static_cast<int>(gwErr));
    ui_check(ui, "quickdraw-gworld-32bit", gw_ok, buf);

    if (icu_ok && gw_ok) {
        const int stride = kCanvasW * 4;
        std::vector<uint8_t> canvas(static_cast<size_t>(stride * kCanvasH), 0xFF);
        std::vector<WcProbeCheck> checks;
        wc_probe_run(kCanvasW, kCanvasH, canvas.data(), stride, checks, ui_step_cb, &ui);

        PixMapHandle pm = GetGWorldPixMap(ui.gworld);
        if (LockPixels(pm)) {
            uint8_t *dstBase = reinterpret_cast<uint8_t *>(GetPixBaseAddr(pm));
            int dstStride = ((*pm)->rowBytes) & 0x3FFF;
            for (int y = 0; y < kCanvasH; ++y) {
                std::memcpy(dstBase + y * dstStride,
                            canvas.data() + static_cast<size_t>(y * stride),
                            static_cast<size_t>(stride));
            }
            UnlockPixels(pm);
        }

        for (const auto &c : checks)
            ui_check(ui, c.name.c_str(), c.ok, c.detail);
    }

    char ip_str[32] = "0.0.0.0";
    int http_ready = os9_http_log_ready(ui.http);
    if (ui.http)
        os9_http_log_ip(ui.http, ip_str, sizeof(ip_str));
    std::snprintf(buf, sizeof(buf), "http://%s:%u/log", ip_str, static_cast<unsigned>(kHttpPort));
    ui_check(ui, "os9-ot-http-server", http_ready == 1, buf);

    std::snprintf(buf, sizeof(buf), "Summary: %d passed, %d failed", ui.passed, ui.failed);
    ui_line(ui, buf);
    if (ui.http)
        os9_http_log_set_status(ui.http, 3, ui.passed, ui.failed, 1);
    ui_line(ui, "Click mouse, press key, or GET /quit to exit.");

    if (ui.log) {
        std::fclose(ui.log);
        ui.log = nullptr;
    }
    ui_redraw(ui);
    ui_serve_loop(ui);

    if (ui.gworld)
        DisposeGWorld(ui.gworld);
    if (ui.http)
        os9_http_log_stop(ui.http);
    return ui.failed ? 1 : 0;
}
