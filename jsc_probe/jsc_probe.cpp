// JSCProbe (Stage 2): Classic Mac OS 9 probe verifying WebKit 2.44.4
// JavaScriptCore CLoop (ENABLE_C_LOOP=1, ENABLE_JIT=0) on PPC32 Big-Endian PEF
// with ICU4C 74.2 big-endian icudt74b.dat loaded into TempMem.
//
// Pull results remotely:
//   curl http://<mac-ip>:8080/log
//   curl http://<mac-ip>:8080/status
//   curl http://<mac-ip>:8080/quit

#include <config.h>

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

#include <wtf/MainThread.h>
#include <wtf/Threading.h>

#include <JavaScriptCore/InitializeThreading.h>
#include <JavaScriptCore/JavaScript.h>

#include <Multiverse.h>

extern "C" void os9_wtf_set_trace_handler(void (*handler)(const char *msg));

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

void ui_redraw(ProbeUI &ui)
{
    if (!ui.win) return;
    if (ui.lines.size() > 31) {
        ui_redraw(ui);
        return;
    }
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
        std::fprintf(ui.log, "%s\r", line.c_str());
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

void ui_pump_events(ProbeUI &ui, int max_iters)
{
    EventRecord ev;
    for (int i = 0; i < max_iters; ++i) {
        if (ui.http) os9_http_log_poll(ui.http);
        if (!WaitNextEvent(everyEvent, &ev, 0, nullptr)) break;
        if (ev.what == updateEvt) {
            WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
            BeginUpdate(w);
            if (w == ui.win) ui_redraw(ui);
            EndUpdate(w);
        }
    }
}

void ui_commit_log(ProbeUI &ui)
{
    if (ui.log) {
        std::fflush(ui.log);
        std::fclose(ui.log);
        ui.log = std::fopen("JSCProbe.log", "a");
    }
}

void ui_step(ProbeUI &ui, const char *step)
{
    ui_line(ui, std::string("... ") + step);
    ui_commit_log(ui);
    ui_redraw(ui);
    ui_pump_events(ui, 6);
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
    ui_commit_log(ui);
    ui_redraw(ui);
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

void on_wtf_trace(const char *msg)
{
    if (g_probe_ui && msg && os9_is_main_thread()) {
        ui_step(*g_probe_ui, msg);
    }
}

void on_wtf_crash(const char *msg)
{
    if (g_probe_ui) {
        ui_line(*g_probe_ui, std::string("WTF/JSC CRASH: ") + (msg ? msg : "(null)"));
        if (g_probe_ui->http) {
            os9_http_log_set_status(g_probe_ui->http, 2, g_probe_ui->passed, g_probe_ui->failed + 1, 1);
        }
        if (g_probe_ui->log) std::fflush(g_probe_ui->log);
        ui_redraw(*g_probe_ui);
        ui_serve_loop(*g_probe_ui);
        if (g_probe_ui->http) os9_http_log_stop(g_probe_ui->http);
    }
    ExitToShell();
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

std::string js_string_to_utf8(JSStringRef str)
{
    if (!str) return "";
    size_t maxLen = JSStringGetMaximumUTF8CStringSize(str);
    std::string out(maxLen, '\0');
    size_t written = JSStringGetUTF8CString(str, out.data(), maxLen);
    if (written > 0 && out[written - 1] == '\0') out.resize(written - 1);
    else out.resize(written);
    return out;
}

bool eval_expect_true(JSGlobalContextRef ctx, const char *expr, std::string &detail)
{
    std::string wrapped = std::string("String(") + expr + ")";
    JSStringRef script = JSStringCreateWithUTF8CString(wrapped.c_str());
    JSValueRef exception = nullptr;
    JSValueRef result = JSEvaluateScript(ctx, script, nullptr, nullptr, 1, &exception);
    JSStringRelease(script);

    if (exception) {
        JSStringRef excStr = JSValueToStringCopy(ctx, exception, nullptr);
        detail = "EXC: " + js_string_to_utf8(excStr);
        if (excStr) JSStringRelease(excStr);
        return false;
    }
    if (!result) {
        detail = "null result";
        return false;
    }
    JSStringRef resStr = JSValueToStringCopy(ctx, result, nullptr);
    std::string s = js_string_to_utf8(resStr);
    if (resStr) JSStringRelease(resStr);
    if (s == "true") {
        detail.clear();
        return true;
    }
    detail = s.substr(0, 64);
    return false;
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
            if (WaitNextEvent(everyEvent, &ev, 1, nullptr) && ev.what == updateEvt) {
                WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
                BeginUpdate(w);
                if (w == ui.win) ui_redraw(ui);
                EndUpdate(w);
            }
        }
    }
    ui_pump_events(ui, 10);

    char buf[200];
    std::snprintf(buf, sizeof(buf),
                  "Chromilla Stage 2 JSCProbe (WebKit 2.44.4 JSC CLoop, GCC %d.%d.%d)",
                  __GNUC__, __GNUC_MINOR__, __GNUC_PATCHLEVEL__);
    ui_line(ui, buf);
    std::snprintf(buf, sizeof(buf),
                  "App heap free: %ld KB | TempMem free: %lu KB | Stack: %ld KB",
                  static_cast<long>(FreeMem() / 1024),
                  static_cast<unsigned long>(os9_free_temp_mem() / 1024),
                  static_cast<long>(StackSpace() / 1024));
    ui_line(ui, buf);
    ui_redraw(ui);
    ui_commit_log(ui);

    // 1. Load ICU data
    ui_step(ui, "step 1: loading icudt74b.dat into TempMem");
    std::string detail;
    bool icu_ok = load_icu_data_into_tempmem(detail);
    ui_check(ui, "icu74b-tempmem-load", icu_ok, detail);
    ui_redraw(ui);
    ui_commit_log(ui);

    // 2. Initialize WTF + JSC (granular checkpoints)
    ui_step(ui, "step 2a: WTF::initialize()");
    WTF::initialize();
    ui_step(ui, "step 2b: WTF::initializeMainThread()");
    WTF::initializeMainThread();
    ui_step(ui, "step 2c: JSC::initialize()");
    JSC::initialize();
    ui_step(ui, "step 2d-0: test os9_aligned_alloc(16384, 16384)");
    {
        void *p = os9_aligned_alloc(16384u, 16384u);
        std::snprintf(buf, sizeof(buf), "aligned16k=%p mod16k=%lu",
                      p, static_cast<unsigned long>(reinterpret_cast<uintptr_t>(p) & 16383u));
        bool ok = (p != nullptr) && ((reinterpret_cast<uintptr_t>(p) & 16383u) == 0u);
        if (p) os9_aligned_free(p);
        ui_check(ui, "os9-aligned-16k", ok, buf);
    }
    ui_step(ui, "step 2d-1: JSContextGroupCreate()");
    JSContextGroupRef grp = JSContextGroupCreate();
    ui_check(ui, "jsc-vm-group-create", grp != nullptr);
    ui_step(ui, "step 2d-2: JSGlobalContextCreateInGroup()");
    JSGlobalContextRef ctx = grp ? JSGlobalContextCreateInGroup(grp, nullptr) : nullptr;
    ui_check(ui, "jsc-vm-context-create", ctx != nullptr);
    os9_wtf_set_trace_handler(nullptr);
    ui_redraw(ui);
    ui_commit_log(ui);

    if (ctx) {
        struct JsTest {
            const char *name;
            const char *expr;
        };
        static const JsTest kTests[] = {
            {"jsc-hello-1plus1", "1 + 1 === 2"},
            {"jsc-arith-ieee754",
             "(0.1 + 0.2).toFixed(2) === '0.30' && (2 ** 53 + 1) === 2 ** 53 && (7 / 2 | 0) === 3 && Math.hypot(3, 4) === 5"},
            {"jsc-cloop-loop-closures",
             "(() => { let s = 0; const add = x => y => (x + y) | 0; const a3 = add(3); for (let i = 0; i < 50000; i++) s = (s + a3(i)) | 0; return s === 1250125000; })()"},
            {"jsc-es2023-classes-collections",
             "(() => { class A { #x = 40; get x() { return this.#x; } } class B extends A { inc() { return this.x + 2; } } const m = new Map([['k', new B().inc()]]); const s = new Set([1, 1, 2]); function* g() { yield 10; yield 20; } return m.get('k') === 42 && s.size === 2 && [...g()].join(',') === '10,20'; })()"},
            {"jsc-bigint-typedarray",
             "(() => { const b = new ArrayBuffer(4); new DataView(b).setUint32(0, 0x11223344, false); return new Uint8Array(b)[0] === 0x11 && (2n ** 64n).toString() === '18446744073709551616'; })()"},
            {"jsc-yarr-regexp-unicode",
             "/(\\d+)-(\\d+)/.exec('a 12-34')[2] === '34' && 'aBc'.replace(/b/i, 'x') === 'axc' && /\\p{L}+/u.test('\\u00e9t\\u00e9')"},
            {"jsc-json-unicode",
             "JSON.stringify(JSON.parse('{\"a\":[1,true,null,\"ok\"]}')) === '{\"a\":[1,true,null,\"ok\"]}' && '\\u00c9cole'.toLowerCase() === '\\u00e9cole' && [...'a\\u{1f600}'].length === 2"},
            {"jsc-intl-date",
             "new Date(Date.UTC(2000, 0, 2)).toISOString() === '2000-01-02T00:00:00.000Z' && new Intl.NumberFormat('en-US').format(1234567) === '1,234,567'"},
            {"jsc-intl-datetime-collator",
             "new Intl.DateTimeFormat('en-US',{timeZone:'UTC',year:'numeric',month:'2-digit',day:'2-digit'}).format(new Date(Date.UTC(2026,11,29))) === '12/29/2026' && new Intl.Collator('fr').compare('a','\\u00e9') < 0 && new Intl.PluralRules('en-US').select(1) === 'one'"},
            {"jsc-promise-microtasks",
             "(() => { let out = ''; Promise.resolve('a').then(v => { out += v; return 'b'; }).then(v => { out += v; }); (async () => { const x = await Promise.all([1,2,3]); out += x.reduce((a,b)=>a+b,0); })(); return out === ''; })()"},
            {"jsc-proxy-reflect-symbol",
             "(() => { const sym = Symbol('s'); const t = { a: 1, [sym]: 41 }; const p = new Proxy(t, { get(o, k, r) { return Reflect.get(o, k, r) + (k === 'a' ? 1 : 0); } }); const obj = { [Symbol.toPrimitive]() { return 40; } }; return p.a === 2 && p[sym] === 41 && (obj + 2) === 42; })()"},
            {"jsc-weakmap-weakset",
             "(() => { const wm = new WeakMap(), ws = new WeakSet(); const k = {}; wm.set(k, 99); ws.add(k); const ok = wm.get(k) === 99 && ws.has(k); wm.delete(k); ws.delete(k); return ok && !wm.has(k) && !ws.has(k); })()"},
            {"jsc-eval-new-function",
             "eval('6 * 7') === 42 && new Function('a', 'b', 'return a + b')(19, 23) === 42"},
            {"jsc-try-catch-finally-throw",
             "(() => { let fin = 0, msg = ''; try { throw new TypeError('boom'); } catch (e) { msg = e.message; } finally { fin = 1; } let rec = 0; try { (function r(){ return r(); })(); } catch (e) { rec = e instanceof RangeError ? 1 : 0; } return msg === 'boom' && fin === 1 && rec === 1; })()"},
            {"jsc-es2023-array-methods",
             "(() => { const a = [3, 1, 2]; const s = a.toSorted(); const r = a.toReversed(); return a[0] === 3 && s.join(',') === '1,2,3' && r.join(',') === '2,1,3' && a.at(-1) === 2 && a.findLast(x => x > 1) === 2 && Object.hasOwn(a, 0) && 'a-b-c'.replaceAll('-', ':') === 'a:b:c'; })()"},
            {"jsc-gc-stress-20k",
             "(() => { let k = 0; for (let i = 0; i < 20000; i++) { const o = { i, s: 'v' + i }; o.self = o; k += o.i & 1; } return k === 10000; })()"},
        };

        for (const auto &t : kTests) {
            ui_step(ui, t.name);
            detail.clear();
            bool ok = eval_expect_true(ctx, t.expr, detail);
            ui_check(ui, t.name, ok, detail);
        }

        // Drain microtasks queued by jsc-promise-microtasks
        {
            ui_step(ui, "jsc-promise-microtask-drain");
            detail.clear();
            const char *drain =
                "globalThis.__mt = '';"
                "Promise.resolve('a').then(v => { __mt += v; return 'b'; }).then(v => { __mt += v; });"
                "(async () => { const x = await Promise.all([1, 2, 3]); __mt += x.reduce((p, q) => p + q, 0); })();"
                "true";
            std::string tmp;
            eval_expect_true(ctx, drain, tmp);
            bool ok = eval_expect_true(ctx, "globalThis.__mt === 'ab6'", detail);
            ui_check(ui, "jsc-promise-microtask-drain", ok, detail);
        }

        // Explicit full GC cycle
        ui_step(ui, "jsc-explicit-gc");
        JSGarbageCollect(ctx);
        std::snprintf(buf, sizeof(buf), "TempMem free: %lu KB",
                      static_cast<unsigned long>(os9_free_temp_mem() / 1024));
        ui_check(ui, "jsc-gc-collect", true, buf);

        JSGlobalContextRelease(ctx);
    }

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
