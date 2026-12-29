// JSCProbe (Stage 2): Classic Mac OS 9 probe verifying WebKit 2.44.4
// JavaScriptCore CLoop (ENABLE_C_LOOP=ON, ENABLE_JIT=OFF, PPC32 Big-Endian PEF)
// + ICU4C 74.2 big-endian icudt74b.dat loaded into TempMem.
//
// Pull results remotely from any machine on the LAN:
//   curl http://<mac-ip>:8080/log
//   curl http://<mac-ip>:8080/status
//   curl http://<mac-ip>:8080/quit

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <os9_compat.h>
#include <os9_http_log.h>
#include <sys/mman.h>

#include <unicode/udata.h>
#include <unicode/utypes.h>

#include <JavaScriptCore/JavaScript.h>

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

void ui_redraw(ProbeUI &ui)
{
    if (!ui.win) return;
    SetPort(ui.win);
    Rect bounds = ui.win->portRect;
    EraseRect(&bounds);
    TextFont(4);
    TextSize(9);
    short y = 14;
    for (const auto &line : ui.lines) {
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
        os9_http_log_set_status(ui.http, 2, ui.passed, ui.failed, 0);
    }
}

bool load_icu_data_into_tempmem(std::string &detail)
{
    static void *s_icu_buf = nullptr;
    FILE *fp = std::fopen("icudt74b.dat", "rb");
    if (!fp) fp = std::fopen(":icudt74b.dat", "rb");
    if (!fp) {
        detail = "icudt74b.dat not found next to JSCProbe";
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
    size_t got = std::fread(s_icu_buf, 1, static_cast<size_t>(sz), fp);
    std::fclose(fp);
    if (got != static_cast<size_t>(sz)) {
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

std::string js_eval_str(JSGlobalContextRef ctx, const char *code, bool &ok)
{
    ok = false;
    JSStringRef script = JSStringCreateWithUTF8CString(code);
    JSValueRef exc = nullptr;
    JSValueRef res = JSEvaluateScript(ctx, script, nullptr, nullptr, 1, &exc);
    JSStringRelease(script);
    if (exc || !res) {
        if (exc) {
            JSStringRef es = JSValueToStringCopy(ctx, exc, nullptr);
            if (es) {
                char buf[256] = {};
                JSStringGetUTF8CString(es, buf, sizeof(buf));
                JSStringRelease(es);
                return std::string("EXC: ") + buf;
            }
        }
        return "EXC: null";
    }
    JSStringRef s = JSValueToStringCopy(ctx, res, nullptr);
    if (!s) return "";
    char buf[256] = {};
    JSStringGetUTF8CString(s, buf, sizeof(buf));
    JSStringRelease(s);
    ok = true;
    return std::string(buf);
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
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(nullptr);
    InitCursor();

    ProbeUI ui;
    ui.log = std::fopen("JSCProbe.log", "w");
    ui.http = os9_http_log_start(kHttpPort);

    Rect wr = {40, 20, 440, 620};
    ui.win = NewCWindow(nullptr, &wr,
                        reinterpret_cast<ConstStr255Param>("\pChromilla Stage 2 JSCProbe"),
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
                  "Chromilla Stage 2 JSCProbe (WebKit 2.44.4 CLoop, GCC %d.%d.%d)",
                  __GNUC__, __GNUC_MINOR__, __GNUC_PATCHLEVEL__);
    ui_line(ui, buf);
    std::snprintf(buf, sizeof(buf),
                  "App heap free: %ld KB | TempMem free: %lu KB | Stack: %ld KB",
                  static_cast<long>(FreeMem() / 1024),
                  static_cast<unsigned long>(os9_free_temp_mem() / 1024),
                  static_cast<long>(StackSpace() / 1024));
    ui_line(ui, buf);

    // 1. Load big-endian ICU data into TempMem
    std::string icu_detail;
    bool icu_ok = load_icu_data_into_tempmem(icu_detail);
    ui_check(ui, "icu74b-tempmem-load", icu_ok, icu_detail);

    // 2. Create JSC VM + GlobalContext
    JSGlobalContextRef ctx = JSGlobalContextCreate(nullptr);
    ui_check(ui, "jsc-vm-context-create", ctx != nullptr);

    if (ctx) {
        bool ok = false;

        // 3. IEEE-754 NaN-boxing + Int32 + BigInt
        std::string r3 = js_eval_str(ctx,
            "(() => {"
            "  const b = (2n ** 64n) + 42n;"
            "  const z = Object.is(-0, -0) && !Object.is(-0, +0);"
            "  const n = Number.isNaN(0/0) && !Number.isFinite(1/0);"
            "  return (z && n && b.toString() === '18446744073709551658') ? 'ok:' + (19 + 23) : 'bad';"
            "})()", ok);
        ui_check(ui, "jsc-nanbox-bigint", ok && r3 == "ok:42", r3);

        // 4. ES2023 syntax: classes, arrows, destructuring, Map/Set, Proxy, Array.toSorted/at
        std::string r4 = js_eval_str(ctx,
            "(() => {"
            "  class Box { #v; constructor(v) { this.#v = v; } get val() { return this.#v; } }"
            "  const arr = [3, 1, 4, 1, 5].toSorted((a,b) => a - b);"
            "  const m = new Map([['k', new Box(arr.at(-1))]]);"
            "  const p = new Proxy({x: 10}, { get(t, k) { return t[k] * 2; } });"
            "  return `${m.get('k').val},${p.x},${[...new Set(arr)].length}`;"
            "})()", ok);
        ui_check(ui, "jsc-es2023-syntax", ok && r4 == "5,20,4", r4);

        // 5. YARR RegExp + Unicode property escapes
        std::string r5 = js_eval_str(ctx,
            "(() => {"
            "  const m = 'MacOS9-WebKit2444'.match(/^(?<os>[A-Za-z0-9]+)-(?<eng>\\p{Letter}+)(?<ver>\\d+)$/u);"
            "  return m ? `${m.groups.os}:${m.groups.eng}:${m.groups.ver}` : 'nomatch';"
            "})()", ok);
        ui_check(ui, "jsc-yarr-unicode-regexp", ok && r5 == "MacOS9:WebKit:2444", r5);

        // 6. JSON + Intl (backed by icudt74b.dat)
        std::string r6 = js_eval_str(ctx,
            "(() => {"
            "  const o = JSON.parse('{\"a\":1,\"b\":[2,3]}');"
            "  const nf = new Intl.NumberFormat('en-US').format(1234567);"
            "  return `${o.a + o.b[1]}:${nf}`;"
            "})()", ok);
        ui_check(ui, "jsc-json-intl", ok && r6 == "4:1,234,567", r6);

        // 7. TypedArray + DataView Big-Endian verification
        std::string r7 = js_eval_str(ctx,
            "(() => {"
            "  const buf = new ArrayBuffer(4);"
            "  new DataView(buf).setUint32(0, 0x12345678, false);"
            "  const u8 = new Uint8Array(buf);"
            "  return `${u8[0].toString(16)},${u8[3].toString(16)}`;"
            "})()", ok);
        ui_check(ui, "jsc-typedarray-be", ok && r7 == "12,78", r7);

        // 8. Conservative GC stress (20,000 objects + explicit GC)
        std::string r8 = js_eval_str(ctx,
            "(() => {"
            "  let sum = 0;"
            "  for (let i = 0; i < 20000; ++i) { const o = { i, s: 'v' + i }; sum += o.i; }"
            "  return String(sum);"
            "})()", ok);
        JSGarbageCollect(ctx);
        ui_check(ui, "jsc-gc-stress-20k", ok && r8 == "199990000", r8);

        // 9. CLoop benchmark: fib(22)
        struct timespec t0 {}, t1 {};
        clock_gettime(CLOCK_MONOTONIC, &t0);
        std::string r9 = js_eval_str(ctx,
            "(() => { function fib(n) { return n < 2 ? n : fib(n-1) + fib(n-2); } return String(fib(22)); })()",
            ok);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        long ms = static_cast<long>((t1.tv_sec - t0.tv_sec) * 1000LL + (t1.tv_nsec - t0.tv_nsec) / 1000000LL);
        std::snprintf(buf, sizeof(buf), "fib(22)=%s in %ld ms", r9.c_str(), ms);
        ui_check(ui, "jsc-cloop-bench", ok && r9 == "17711", buf);

        JSGlobalContextRelease(ctx);
    }

    // 10. Open Transport HTTP log server status
    char ip_str[32] = "0.0.0.0";
    int http_ready = os9_http_log_ready(ui.http);
    if (ui.http) os9_http_log_ip(ui.http, ip_str, sizeof(ip_str));
    std::snprintf(buf, sizeof(buf), "http://%s:%u/log", ip_str, static_cast<unsigned>(kHttpPort));
    ui_check(ui, "os9-ot-http-server", http_ready == 1, buf);

    std::snprintf(buf, sizeof(buf), "Summary: %d passed, %d failed", ui.passed, ui.failed);
    ui_line(ui, "");
    ui_line(ui, buf);
    if (ui.http) os9_http_log_set_status(ui.http, 2, ui.passed, ui.failed, 1);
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
