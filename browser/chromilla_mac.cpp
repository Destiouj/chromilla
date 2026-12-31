/* Chromilla Classic Mac OS 9 Browser Shell (Stage 4).
 * Pure Classic Mac OS 9 Toolbox UI (QuickDraw, TextEdit, Control Manager, Menus)
 * talking to WebKit 2.44.4 via chromilla_engine.h — zero WebKit headers here. */
#include "chromilla_engine.h"
#include "chromilla_updater.h"

#include <os9_compat.h>
#include <os9_http_log.h>
#include <os9_net.h>
#include <sys/mman.h>
#include <unicode/udata.h>
#include <unicode/utypes.h>

#include <Multiverse.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr uint16_t kDebugHttpPort = 8080;
constexpr int kToolbarH = 34;
constexpr int kStatusH = 20;
constexpr int kScrollW = 15;
constexpr int kMinWinW = 420;
constexpr int kMinWinH = 300;

enum {
    kMenuApple = 128,
    kMenuFile  = 129,
    kMenuEdit  = 130,
    kMenuGo    = 131,
    kMenuOpts  = 132
};

struct ToolbarButton {
    Rect rect;
    const char *label;
    int id;
};

enum {
    kBtnBack = 1,
    kBtnFwd,
    kBtnReload,
    kBtnHome,
    kBtnGo
};

struct BrowserApp {
    WindowPtr win { nullptr };
    GWorldPtr gworld { nullptr };
    ControlHandle vscroll { nullptr };
    TEHandle urlTE { nullptr };
    Os9HttpLogServer *httpLog { nullptr };
    FILE *logFile { nullptr };
    ChromillaEngine *engine { nullptr };
    ChromillaUpdater *updater { nullptr };

    int winW { 640 };
    int winH { 460 };
    int viewW { 0 };
    int viewH { 0 };

    std::vector<uint8_t> framebuffer;
    int fbStride { 0 };

    Rect urlBoxRect { 0, 0, 0, 0 };
    Rect urlTextRect { 0, 0, 0, 0 };
    ToolbarButton buttons[5];

    bool urlFocused { false };
    bool running { true };
    bool isLoading { false };
    double progress { 0.0 };
    std::string statusText { "Starting Chromilla..." };
    std::string currentURL { "about:home" };
    std::string pageTitle { "Chromilla" };

    unsigned long lastClickTicks { 0 };
    Point lastClickPt { 0, 0 };
    int clickCount { 1 };
    unsigned long lastPaintTicks { 0 };
    unsigned long lastHoverTicks { 0 };
    unsigned long lastScrollSyncTicks { 0 };
    unsigned long loadStartTicks { 0 };
    Os9NetStats loadStartStats { };
    bool chromeDirty { true };

    /* Remote auto-upload logger -> tools/log_server.py (default 10.0.2.2:8088 for QEMU SLIRP) */
    std::string remoteHost { "10.0.2.2" };
    uint16_t remotePort { 8088 };
    bool remoteEnabled { true };
    bool remoteBackoff { false };
    unsigned long remoteNextTryTicks { 0 };
    unsigned long remoteLastFlushTicks { 0 };
    uint32_t remoteLogHandle { 0 };
    uint32_t remoteSnapHandle { 0 };
    std::string remoteQueue;
    std::string remoteInFlight;
    std::vector<uint8_t> remoteSnapBuf;
    bool pendingSnapshot { false };
    unsigned long pendingSnapTicks { 0 };

    MenuHandle mOpts { nullptr };
};

static BrowserApp *g_app = nullptr;

/* ---- Classic Mac OS 9 helpers ---- */

static void setWindowTitleUTF8(WindowPtr win, const std::string &title)
{
    if (!win)
        return;
    /* Classic Mac OS 9 window titles use Mac Roman; simplify common UTF-8 punctuation to ASCII */
    std::string clean;
    clean.reserve(title.size());
    for (size_t i = 0; i < title.size() && clean.size() < 240; ) {
        unsigned char c = static_cast<unsigned char>(title[i]);
        if (c < 0x80) {
            clean.push_back(static_cast<char>(c));
            ++i;
        } else if (c == 0xE2 && i + 2 < title.size() &&
                   static_cast<unsigned char>(title[i + 1]) == 0x80) {
            unsigned char b2 = static_cast<unsigned char>(title[i + 2]);
            if (b2 == 0x93 || b2 == 0x94) clean.push_back('-');
            else if (b2 == 0x98 || b2 == 0x99) clean.push_back('\'');
            else if (b2 == 0x9C || b2 == 0x9D) clean.push_back('"');
            else clean.push_back(' ');
            i += 3;
        } else {
            ++i;
        }
    }
    unsigned char pstr[256];
    size_t n = std::min<size_t>(clean.size(), 250);
    pstr[0] = static_cast<unsigned char>(n);
    std::memcpy(pstr + 1, clean.data(), n);
    SetWTitle(win, pstr);
}

static unsigned macModsToChromilla(unsigned short macMods)
{
    unsigned m = 0;
    if (macMods & shiftKey)   m |= CHROMILLA_MOD_SHIFT;
    if (macMods & ControlKey) m |= CHROMILLA_MOD_CTRL;
    if (macMods & optionKey)  m |= CHROMILLA_MOD_ALT;
    if (macMods & cmdKey)     m |= CHROMILLA_MOD_META;
    return m;
}

static bool loadICUDataIntoTempMem(std::string &msg)
{
    static const char *const kPaths[] = { "icudt74b.dat", ":icudt74b.dat", nullptr };
    FILE *f = nullptr;
    for (int i = 0; kPaths[i]; ++i) {
        f = std::fopen(kPaths[i], "rb");
        if (f) break;
    }
    if (!f) {
        msg = "icudt74b.dat not found in Chromilla folder!";
        return false;
    }
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (sz <= 0) {
        std::fclose(f);
        msg = "icudt74b.dat is empty";
        return false;
    }
    void *buf = mmap(nullptr, static_cast<size_t>(sz), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (buf == MAP_FAILED) {
        std::fclose(f);
        msg = "Out of TempMem for icudt74b.dat";
        return false;
    }
    size_t got = std::fread(buf, 1, static_cast<size_t>(sz), f);
    std::fclose(f);
    if (got != static_cast<size_t>(sz)) {
        msg = "Short read loading icudt74b.dat";
        return false;
    }
    UErrorCode err = U_ZERO_ERROR;
    udata_setCommonData(buf, &err);
    return U_SUCCESS(err);
}

static void loadRemoteLogConfig(BrowserApp &app)
{
    static const char *const kPaths[] = { "log_host.txt", ":log_host.txt", nullptr };
    FILE *f = nullptr;
    for (int i = 0; kPaths[i]; ++i) {
        f = std::fopen(kPaths[i], "rb");
        if (f) break;
    }
    if (!f)
        return;
    char buf[128] = { 0 };
    size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
    std::fclose(f);
    buf[n] = '\0';
    std::string s(buf);
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t'))
        s.pop_back();
    if (s.empty() || s == "off" || s == "none" || s == "0") {
        app.remoteEnabled = false;
        return;
    }
    auto colon = s.find(':');
    if (colon != std::string::npos) {
        app.remoteHost = s.substr(0, colon);
        int p = std::atoi(s.substr(colon + 1).c_str());
        if (p > 0 && p < 65536)
            app.remotePort = static_cast<uint16_t>(p);
    } else {
        app.remoteHost = s;
    }
}

static void remoteLogDone(void *ctx)
{
    auto *app = static_cast<BrowserApp *>(ctx);
    app->remoteLogHandle = 0;
    app->remoteInFlight.clear();
    app->remoteBackoff = false;
}

static void remoteLogErr(void *ctx, int, const char *)
{
    auto *app = static_cast<BrowserApp *>(ctx);
    app->remoteLogHandle = 0;
    /* Re-queue unsent lines up to cap so transient failures keep logs */
    if (!app->remoteInFlight.empty() && app->remoteQueue.size() < 48u * 1024u) {
        app->remoteQueue.insert(0, app->remoteInFlight);
    }
    app->remoteInFlight.clear();
    app->remoteBackoff = true;
    app->remoteNextTryTicks = static_cast<unsigned long>(TickCount()) + 60UL * 15UL;
}

static void remoteSnapDone(void *ctx)
{
    auto *app = static_cast<BrowserApp *>(ctx);
    app->remoteSnapHandle = 0;
    app->remoteSnapBuf.clear();
}

static void remoteSnapErr(void *ctx, int, const char *)
{
    auto *app = static_cast<BrowserApp *>(ctx);
    app->remoteSnapHandle = 0;
    app->remoteSnapBuf.clear();
    app->remoteBackoff = true;
    app->remoteNextTryTicks = static_cast<unsigned long>(TickCount()) + 60UL * 15UL;
}

static void flushRemoteLog(BrowserApp &app, bool force)
{
    if (!app.remoteEnabled || !app.engine || app.remoteLogHandle != 0 || app.remoteQueue.empty())
        return;
    unsigned long now = static_cast<unsigned long>(TickCount());
    if (app.remoteBackoff && static_cast<long>(now - app.remoteNextTryTicks) < 0 && !force)
        return;
    if (!force && (now - app.remoteLastFlushTicks) < 75u && app.remoteQueue.size() < 2048u)
        return;

    app.remoteInFlight.swap(app.remoteQueue);
    app.remoteLastFlushTicks = now;

    static const Os9NetHeader kHdrs[] = {
        { "Content-Type", "text/plain; charset=utf-8" }
    };
    Os9NetRequest req;
    std::memset(&req, 0, sizeof(req));
    req.method = "POST";
    req.scheme = "http";
    req.host = app.remoteHost.c_str();
    req.port = app.remotePort;
    req.path = "/log";
    req.headers = kHdrs;
    req.header_count = 1;
    req.body = reinterpret_cast<const uint8_t *>(app.remoteInFlight.data());
    req.body_len = app.remoteInFlight.size();
    req.timeout_ms = 4000;

    Os9NetCallbacks cb = { &app, nullptr, nullptr, remoteLogDone, remoteLogErr };
    app.remoteLogHandle = os9_net_start(&req, &cb);
    if (!app.remoteLogHandle) {
        app.remoteBackoff = true;
        app.remoteNextTryTicks = now + 60UL * 15UL;
        app.remoteInFlight.clear();
    }
}

static void uploadSnapshotNow(BrowserApp &app)
{
    if (!app.remoteEnabled || !app.engine || app.remoteSnapHandle != 0 || app.framebuffer.empty())
        return;
    /* Downsample 2x for fast instant upload over QEMU SLIRP (~200-260 KB) */
    int sw = std::max(1, app.viewW / 2);
    int sh = std::max(1, app.viewH / 2);
    int outStride = sw * 4;
    app.remoteSnapBuf.resize(static_cast<size_t>(outStride * sh));
    for (int y = 0; y < sh; ++y) {
        const uint32_t *src = reinterpret_cast<const uint32_t *>(
            app.framebuffer.data() + static_cast<size_t>((y * 2) * app.fbStride));
        uint32_t *dst = reinterpret_cast<uint32_t *>(
            app.remoteSnapBuf.data() + static_cast<size_t>(y * outStride));
        for (int x = 0; x < sw; ++x)
            dst[x] = src[x * 2];
    }

    char wStr[16], hStr[16], sStr[16];
    std::snprintf(wStr, sizeof(wStr), "%d", sw);
    std::snprintf(hStr, sizeof(hStr), "%d", sh);
    std::snprintf(sStr, sizeof(sStr), "%d", outStride);
    std::string pageHdr = app.currentURL;
    if (pageHdr.size() > 120)
        pageHdr.resize(120);

    Os9NetHeader hdrs[4] = {
        { "Content-Type", "application/octet-stream" },
        { "X-Width", wStr },
        { "X-Height", hStr },
        { "X-Page", pageHdr.c_str() }
    };
    (void)sStr;

    Os9NetRequest req;
    std::memset(&req, 0, sizeof(req));
    req.method = "POST";
    req.scheme = "http";
    req.host = app.remoteHost.c_str();
    req.port = app.remotePort;
    req.path = "/snapshot";
    req.headers = hdrs;
    req.header_count = 4;
    req.body = app.remoteSnapBuf.data();
    req.body_len = app.remoteSnapBuf.size();
    req.timeout_ms = 6000;

    Os9NetCallbacks cb = { &app, nullptr, nullptr, remoteSnapDone, remoteSnapErr };
    app.remoteSnapHandle = os9_net_start(&req, &cb);
    if (!app.remoteSnapHandle)
        app.remoteSnapBuf.clear();
}

static void logMsg(BrowserApp &app, const char *line)
{
    if (!line)
        return;
    if (app.logFile) {
        std::fprintf(app.logFile, "%s\r", line);
        std::fflush(app.logFile);
    }
    if (app.httpLog) {
        os9_http_log_append(app.httpLog, line);
    }
    /* Avoid feedback loop from our own /log and /snapshot upload requests */
    if (app.remoteEnabled &&
        std::strstr(line, "/log") == nullptr &&
        std::strstr(line, "/snapshot") == nullptr) {
        if (app.remoteQueue.size() < 48u * 1024u) {
            app.remoteQueue.append(line);
            app.remoteQueue.push_back('\n');
        }
    }
}

/* ---- URL TextEdit helpers ---- */

static void setUrlBarText(BrowserApp &app, const std::string &url)
{
    app.currentURL = url;
    if (!app.urlTE)
        return;
    TESetText(const_cast<char *>(url.data()), static_cast<long>(url.size()), app.urlTE);
    TESetSelect(static_cast<long>(url.size()), static_cast<long>(url.size()), app.urlTE);
    app.chromeDirty = true;
}

static std::string getUrlBarText(BrowserApp &app)
{
    if (!app.urlTE)
        return app.currentURL;
    CharsHandle h = TEGetText(app.urlTE);
    long len = (*app.urlTE)->teLength;
    if (!h || len <= 0)
        return "";
    std::string out(static_cast<size_t>(len), '\0');
    std::memcpy(out.data(), *h, static_cast<size_t>(len));
    return out;
}

static void focusUrlBar(BrowserApp &app, bool selectAll)
{
    if (!app.urlTE)
        return;
    if (!app.urlFocused) {
        app.urlFocused = true;
        TEActivate(app.urlTE);
    }
    if (selectAll) {
        long len = (*app.urlTE)->teLength;
        TESetSelect(0, len, app.urlTE);
    }
    app.chromeDirty = true;
}

static void unfocusUrlBar(BrowserApp &app)
{
    if (app.urlTE && app.urlFocused) {
        app.urlFocused = false;
        TEDeactivate(app.urlTE);
        app.chromeDirty = true;
    }
}

/* ---- Layout, GWorld & Scrollbar ---- */

static void updateLayout(BrowserApp &app)
{
    if (!app.win)
        return;

    Rect portR = app.win->portRect;
    app.winW = portR.right - portR.left;
    app.winH = portR.bottom - portR.top;
    app.viewW = std::max(160, app.winW - kScrollW);
    app.viewH = std::max(120, app.winH - kToolbarH - kStatusH);

    /* Toolbar buttons: [<] [>] [R] [H] [   URL BAR   ] [Go] */
    short bx = 6;
    const short by1 = 6, by2 = 27;
    app.buttons[0] = { { by1, bx, by2, static_cast<short>(bx + 24) }, "<", kBtnBack };   bx += 28;
    app.buttons[1] = { { by1, bx, by2, static_cast<short>(bx + 24) }, ">", kBtnFwd };    bx += 28;
    app.buttons[2] = { { by1, bx, by2, static_cast<short>(bx + 26) }, "R", kBtnReload }; bx += 30;
    app.buttons[3] = { { by1, bx, by2, static_cast<short>(bx + 26) }, "H", kBtnHome };   bx += 32;

    short goW = 34;
    short goLeft = static_cast<short>(app.winW - goW - 6);
    app.buttons[4] = { { by1, goLeft, by2, static_cast<short>(app.winW - 6) }, "Go", kBtnGo };

    app.urlBoxRect = { by1, bx, by2, static_cast<short>(goLeft - 6) };
    app.urlTextRect = { static_cast<short>(by1 + 3), static_cast<short>(bx + 4),
                        static_cast<short>(by2 - 2), static_cast<short>(goLeft - 9) };

    if (app.urlTE) {
        (*app.urlTE)->destRect = app.urlTextRect;
        (*app.urlTE)->viewRect = app.urlTextRect;
        TECalText(app.urlTE);
    }

    if (app.vscroll) {
        MoveControl(app.vscroll, static_cast<short>(app.winW - kScrollW), static_cast<short>(kToolbarH - 1));
        SizeControl(app.vscroll, static_cast<short>(kScrollW + 1), static_cast<short>(app.viewH + 2));
    }

    /* Reallocate GWorld + Cairo framebuffer if viewport changed */
    int needStride = app.viewW * 4;
    size_t needBytes = static_cast<size_t>(needStride) * static_cast<size_t>(app.viewH);
    if (!app.gworld || app.framebuffer.size() != needBytes || app.fbStride != needStride) {
        if (app.gworld) {
            DisposeGWorld(app.gworld);
            app.gworld = nullptr;
        }
        Rect gwR = { 0, 0, static_cast<short>(app.viewH), static_cast<short>(app.viewW) };
        NewGWorld(&app.gworld, 32, &gwR, nullptr, nullptr, 0);
        app.fbStride = needStride;
        app.framebuffer.assign(needBytes, 0xFF);
        if (app.engine)
            chromilla_engine_resize(app.engine, app.viewW, app.viewH);
    }

    app.chromeDirty = true;
}

static void syncScrollbar(BrowserApp &app)
{
    if (!app.vscroll || !app.engine)
        return;
    int sy = 0, ch = 0, vh = 0;
    chromilla_engine_get_scroll(app.engine, &sy, &ch, &vh);
    int maxScroll = std::max(0, ch - vh);
    /* Clamp to Control Manager 16-bit signed range (0..32000) */
    short cMax = static_cast<short>(std::min(maxScroll, 32000));
    short cVal = 0;
    if (maxScroll > 0) {
        if (maxScroll <= 32000)
            cVal = static_cast<short>(std::clamp(sy, 0, maxScroll));
        else
            cVal = static_cast<short>((static_cast<long long>(sy) * 32000LL) / maxScroll);
    }
    if (GetControlMaximum(app.vscroll) != cMax)
        SetControlMaximum(app.vscroll, cMax);
    if (GetControlValue(app.vscroll) != cVal)
        SetControlValue(app.vscroll, cVal);
}

static void applyScrollbarToEngine(BrowserApp &app)
{
    if (!app.vscroll || !app.engine)
        return;
    int sy = 0, ch = 0, vh = 0;
    chromilla_engine_get_scroll(app.engine, &sy, &ch, &vh);
    int maxScroll = std::max(0, ch - vh);
    short cMax = GetControlMaximum(app.vscroll);
    short cVal = GetControlValue(app.vscroll);
    int targetY = 0;
    if (maxScroll > 0 && cMax > 0) {
        targetY = static_cast<int>((static_cast<long long>(cVal) * maxScroll) / cMax);
    }
    chromilla_engine_scroll_to(app.engine, 0, targetY);
}

/* ---- Drawing (Platinum Toolbar + Status Bar + Zero-Swap CopyBits Viewport) ---- */

static void drawBevelButton(const ToolbarButton &btn, bool enabled, bool active)
{
    RGBColor bg = active ? RGBColor { 0xB800, 0xB800, 0xB800 } : RGBColor { 0xE600, 0xE600, 0xE600 };
    RGBColor hi = { 0xFFFF, 0xFFFF, 0xFFFF };
    RGBColor sh = { 0x8800, 0x8800, 0x8800 };
    RGBColor border = { 0x4400, 0x4400, 0x4400 };
    RGBColor fg = enabled ? RGBColor { 0x0000, 0x0000, 0x0000 } : RGBColor { 0x8800, 0x8800, 0x8800 };

    RGBForeColor(&bg);
    PaintRect(&btn.rect);

    RGBForeColor(&border);
    FrameRect(&btn.rect);

    RGBForeColor(active ? &sh : &hi);
    MoveTo(btn.rect.left + 1, btn.rect.bottom - 2);
    LineTo(btn.rect.left + 1, btn.rect.top + 1);
    LineTo(btn.rect.right - 2, btn.rect.top + 1);

    RGBForeColor(active ? &hi : &sh);
    MoveTo(btn.rect.left + 1, btn.rect.bottom - 2);
    LineTo(btn.rect.right - 2, btn.rect.bottom - 2);
    LineTo(btn.rect.right - 2, btn.rect.top + 1);

    TextFont(0);
    TextSize(10);
    RGBForeColor(&fg);
    short tw = TextWidth(const_cast<char *>(btn.label), 0, static_cast<short>(std::strlen(btn.label)));
    short cx = static_cast<short>((btn.rect.left + btn.rect.right - tw) / 2);
    short cy = static_cast<short>(btn.rect.bottom - 6);
    MoveTo(cx, cy);
    DrawText(const_cast<char *>(btn.label), 0, static_cast<short>(std::strlen(btn.label)));
}

static void drawChrome(BrowserApp &app)
{
    if (!app.win)
        return;
    SetPort(app.win);

    /* Toolbar background (Classic Platinum) */
    RGBColor plat = { 0xDD00, 0xDD00, 0xDD00 };
    RGBColor white = { 0xFFFF, 0xFFFF, 0xFFFF };
    RGBColor dark = { 0x5500, 0x5500, 0x5500 };
    RGBColor black = { 0x0000, 0x0000, 0x0000 };
    RGBColor focusBlue = { 0x3300, 0x6600, 0xCC00 };

    Rect tbRect = { 0, 0, static_cast<short>(kToolbarH), static_cast<short>(app.winW) };
    RGBForeColor(&plat);
    PaintRect(&tbRect);

    RGBForeColor(&dark);
    MoveTo(0, static_cast<short>(kToolbarH - 1));
    LineTo(static_cast<short>(app.winW), static_cast<short>(kToolbarH - 1));

    bool canBack = app.engine && chromilla_engine_can_go_back(app.engine);
    bool canFwd  = app.engine && chromilla_engine_can_go_forward(app.engine);
    app.buttons[2].label = app.isLoading ? "X" : "R";

    drawBevelButton(app.buttons[0], canBack, false);
    drawBevelButton(app.buttons[1], canFwd, false);
    drawBevelButton(app.buttons[2], true, false);
    drawBevelButton(app.buttons[3], true, false);
    drawBevelButton(app.buttons[4], true, false);

    /* URL input field */
    RGBForeColor(&white);
    PaintRect(&app.urlBoxRect);
    RGBForeColor(app.urlFocused ? &focusBlue : &dark);
    FrameRect(&app.urlBoxRect);
    if (app.urlFocused) {
        Rect r2 = app.urlBoxRect;
        InsetRect(&r2, -1, -1);
        FrameRect(&r2);
    }

    RGBForeColor(&black);
    RGBBackColor(&white);
    if (app.urlTE) {
        TEUpdate(&app.urlTextRect, app.urlTE);
    }

    /* Status bar */
    short stTop = static_cast<short>(app.winH - kStatusH);
    Rect stRect = { stTop, 0, static_cast<short>(app.winH), static_cast<short>(app.winW) };
    RGBForeColor(&plat);
    PaintRect(&stRect);
    RGBForeColor(&dark);
    MoveTo(0, stTop);
    LineTo(static_cast<short>(app.winW), stTop);

    /* Status text (left) */
    TextFont(4);
    TextSize(9);
    RGBForeColor(&black);
    RGBBackColor(&plat);
    std::string leftMsg = app.statusText;
    if (leftMsg.size() > 64)
        leftMsg.resize(64);
    MoveTo(8, static_cast<short>(app.winH - 6));
    DrawText(const_cast<char *>(leftMsg.data()), 0, static_cast<short>(leftMsg.size()));

    /* Progress bar + AuBL counter (right, before grow box) */
    short rightEdge = static_cast<short>(app.winW - 22);
    char badge[64];
    unsigned blocked = app.engine ? chromilla_engine_blocked_count(app.engine) : 0u;
    int abOn = app.engine ? chromilla_engine_get_adblock(app.engine) : 0;
    std::snprintf(badge, sizeof(badge), "AuBL:%s(%u)", abOn ? "ON" : "OFF", blocked);
    short bw = TextWidth(badge, 0, static_cast<short>(std::strlen(badge)));
    MoveTo(static_cast<short>(rightEdge - bw), static_cast<short>(app.winH - 6));
    DrawText(badge, 0, static_cast<short>(std::strlen(badge)));

    if (app.isLoading) {
        short pbRight = static_cast<short>(rightEdge - bw - 10);
        short pbLeft = static_cast<short>(pbRight - 80);
        if (pbLeft > 160) {
            Rect pb = { static_cast<short>(stTop + 5), pbLeft, static_cast<short>(app.winH - 5), pbRight };
            RGBForeColor(&white);
            PaintRect(&pb);
            RGBForeColor(&dark);
            FrameRect(&pb);
            int fillW = static_cast<int>((pbRight - pbLeft - 2) * std::clamp(app.progress, 0.05, 1.0));
            Rect fillR = { static_cast<short>(pb.top + 1), static_cast<short>(pb.left + 1),
                           static_cast<short>(pb.bottom - 1), static_cast<short>(pb.left + 1 + fillW) };
            RGBForeColor(&focusBlue);
            PaintRect(&fillR);
        }
    }

    ForeColor(blackColor);
    BackColor(whiteColor);
    DrawGrowIcon(app.win);
    DrawControls(app.win);
    app.chromeDirty = false;
}

static void blitViewportRect(BrowserApp &app, int rx, int ry, int rw, int rh)
{
    if (!app.win || !app.gworld || rw <= 0 || rh <= 0)
        return;
    PixMapHandle pm = GetGWorldPixMap(app.gworld);
    if (!LockPixels(pm))
        return;
    SetPort(app.win);
    ForeColor(blackColor);
    BackColor(whiteColor);
    Rect src = { static_cast<short>(ry), static_cast<short>(rx),
                 static_cast<short>(ry + rh), static_cast<short>(rx + rw) };
    Rect dst = { static_cast<short>(kToolbarH + ry), static_cast<short>(rx),
                 static_cast<short>(kToolbarH + ry + rh), static_cast<short>(rx + rw) };
    CopyBits(reinterpret_cast<BitMap *>(*pm), &app.win->portBits, &src, &dst, srcCopy, nullptr);
    UnlockPixels(pm);
}

static void blitViewport(BrowserApp &app)
{
    blitViewportRect(app, 0, 0, app.viewW, app.viewH);
}

static void paintAndBlitIfDirty(BrowserApp &app, bool force)
{
    if (!app.engine || !app.gworld)
        return;
    unsigned long now = static_cast<unsigned long>(TickCount());
    if (!force && !chromilla_engine_is_dirty(app.engine))
        return;
    /* Pace repaints so heavy mid-load layouts (2s+) don't starve Open Transport networking */
    unsigned long minInterval = app.isLoading ? 150u : 6u;
    if (!force && (now - app.lastPaintTicks) < minInterval)
        return;
    app.lastPaintTicks = now;

    int px = 0, py = 0, pw = 0, ph = 0;
    if (chromilla_engine_paint(app.engine, app.framebuffer.data(), app.fbStride, &px, &py, &pw, &ph)) {
        unsigned long tBlit0 = static_cast<unsigned long>(TickCount());
        PixMapHandle pm = GetGWorldPixMap(app.gworld);
        if (LockPixels(pm)) {
            uint8_t *dstBase = reinterpret_cast<uint8_t *>(GetPixBaseAddr(pm));
            int dstStride = ((*pm)->rowBytes) & 0x3FFF;
            int xOff = px * 4;
            int rowBytes = std::min(pw * 4, dstStride - xOff);
            if (rowBytes > 0) {
                for (int y = py; y < py + ph; ++y) {
                    std::memcpy(dstBase + y * dstStride + xOff,
                                app.framebuffer.data() + static_cast<size_t>(y * app.fbStride + xOff),
                                static_cast<size_t>(rowBytes));
                }
            }
            UnlockPixels(pm);
        }
        blitViewportRect(app, px, py, pw, ph);
        unsigned long blitTicks = static_cast<unsigned long>(TickCount()) - tBlit0;
        if (blitTicks >= 3u) {
            char bbuf[96];
            std::snprintf(bbuf, sizeof(bbuf), "PERF blit: %lums rect=%dx%d",
                          (blitTicks * 1000UL + 30UL) / 60UL, pw, ph);
            logMsg(app, bbuf);
        }
        syncScrollbar(app);
    }
}

/* ---- Engine Callbacks ---- */

static void cbOnTitle(void *ctx, const char *title)
{
    auto *app = static_cast<BrowserApp *>(ctx);
    app->pageTitle = (title && title[0]) ? title : "Chromilla";
    setWindowTitleUTF8(app->win, app->pageTitle + " - Chromilla");
}

static void cbOnURL(void *ctx, const char *url)
{
    auto *app = static_cast<BrowserApp *>(ctx);
    if (url && !app->urlFocused)
        setUrlBarText(*app, url);
}

static void cbOnStatus(void *ctx, const char *status)
{
    auto *app = static_cast<BrowserApp *>(ctx);
    if (status && app->statusText != status) {
        app->statusText = status;
        app->chromeDirty = true;
    }
}

static void cbOnProgress(void *ctx, double progress, int is_loading)
{
    auto *app = static_cast<BrowserApp *>(ctx);
    bool wasLoading = app->isLoading;
    app->progress = progress;
    app->isLoading = (is_loading != 0);
    app->chromeDirty = true;
    if (!wasLoading && app->isLoading) {
        app->loadStartTicks = static_cast<unsigned long>(TickCount());
        os9_net_get_stats(&app->loadStartStats);
    }
    if (wasLoading && !app->isLoading && app->engine) {
        unsigned long dtTicks = static_cast<unsigned long>(TickCount()) - app->loadStartTicks;
        unsigned long totMs = (dtTicks * 1000UL + 30UL) / 60UL;
        Os9NetStats endStats;
        os9_net_get_stats(&endStats);
        char pbuf[256];
        std::snprintf(pbuf, sizeof(pbuf),
                      "PERF load: tot=%lums req=%lu ok=%lu fail=%lu dns=%lu dnsHit=%lu tlsHit=%lu tlsMiss=%lu rx=%luKB tx=%luKB url=%s",
                      totMs,
                      static_cast<unsigned long>(endStats.requests_started - app->loadStartStats.requests_started),
                      static_cast<unsigned long>(endStats.requests_completed - app->loadStartStats.requests_completed),
                      static_cast<unsigned long>(endStats.requests_failed - app->loadStartStats.requests_failed),
                      static_cast<unsigned long>(endStats.dns_lookups - app->loadStartStats.dns_lookups),
                      static_cast<unsigned long>(endStats.dns_cache_hits - app->loadStartStats.dns_cache_hits),
                      static_cast<unsigned long>(endStats.tls_cache_hits - app->loadStartStats.tls_cache_hits),
                      static_cast<unsigned long>(endStats.tls_cache_misses - app->loadStartStats.tls_cache_misses),
                      static_cast<unsigned long>((endStats.bytes_received - app->loadStartStats.bytes_received) / 1024u),
                      static_cast<unsigned long>((endStats.bytes_sent - app->loadStartStats.bytes_sent) / 1024u),
                      app->currentURL.c_str());
        logMsg(*app, pbuf);
        char info[320];
        chromilla_engine_get_page_info(app->engine, info, sizeof(info));
        logMsg(*app, std::string("LOAD_DONE: ").append(info).c_str());
        paintAndBlitIfDirty(*app, true);
        app->pendingSnapshot = true;
        app->pendingSnapTicks = static_cast<unsigned long>(TickCount()) + 20u;
    }
}

static void cbOnDirty(void *ctx)
{
    (void)ctx;
}

static void cbOnLog(void *ctx, const char *line)
{
    auto *app = static_cast<BrowserApp *>(ctx);
    logMsg(*app, line);
}

static void cbUpdaterStatus(void *ctx, const char *status, double progress, int active)
{
    auto *app = static_cast<BrowserApp *>(ctx);
    if (status)
        app->statusText = status;
    if (active) {
        app->progress = progress;
        app->isLoading = true;
    } else if (!app->engine || !chromilla_engine_is_loading(app->engine)) {
        app->isLoading = false;
    }
    app->chromeDirty = true;
}

static void cbUpdaterLog(void *ctx, const char *line)
{
    auto *app = static_cast<BrowserApp *>(ctx);
    logMsg(*app, line);
}

/* ---- Menus ---- */

static void updateOptionsMenuChecks(BrowserApp &app)
{
    if (!app.mOpts || !app.engine)
        return;
    CheckItem(app.mOpts, 1, chromilla_engine_get_adblock(app.engine) != 0);
    CheckItem(app.mOpts, 2, chromilla_engine_get_js_enabled(app.engine) != 0);
}

static void setupMenus(BrowserApp &app)
{
    MenuHandle mApple = NewMenu(kMenuApple, "\p\x14");
    AppendMenu(mApple, "\pAbout Chromilla...;(-");
    AppendResMenu(mApple, 'DRVR');
    InsertMenu(mApple, 0);

    MenuHandle mFile = NewMenu(kMenuFile, "\pFile");
    AppendMenu(mFile, "\pOpen Location.../L;Reload/R;Stop/.;(-;Quit/Q");
    InsertMenu(mFile, 0);

    MenuHandle mEdit = NewMenu(kMenuEdit, "\pEdit");
    AppendMenu(mEdit, "\pCut/X;Copy/C;Paste/V;Clear;Select All/A");
    InsertMenu(mEdit, 0);

    MenuHandle mGo = NewMenu(kMenuGo, "\pGo");
    AppendMenu(mGo, "\pBack/[;Forward/];Home/H;(-;FrogFind;68k.news;DuckDuckGo Lite;Example.com;Hacker News");
    InsertMenu(mGo, 0);

    MenuHandle mOpts = NewMenu(kMenuOpts, "\pOptions");
    AppendMenu(mOpts, "\pAd Blocker (AuBL);JavaScript (JSC);(-;Clear Cookies;Upload Log + Snapshot;Check for Updates...");
    InsertMenu(mOpts, 0);
    app.mOpts = mOpts;

    DrawMenuBar();
}

static void handleMenuCommand(BrowserApp &app, long choice)
{
    short menuID = static_cast<short>(choice >> 16);
    short item = static_cast<short>(choice & 0xFFFF);
    if (menuID == 0)
        return;

    switch (menuID) {
    case kMenuApple:
        if (item == 1) {
            Alert(128, nullptr);
        }
        break;
    case kMenuFile:
        switch (item) {
        case 1: focusUrlBar(app, true); break;
        case 2: chromilla_engine_reload(app.engine); break;
        case 3: chromilla_engine_stop(app.engine); break;
        case 5: app.running = false; break;
        }
        break;
    case kMenuEdit:
        if (app.urlFocused && app.urlTE) {
            switch (item) {
            case 1: TECut(app.urlTE); ZeroScrap(); TEToScrap(); break;
            case 2: TECopy(app.urlTE); ZeroScrap(); TEToScrap(); break;
            case 3: TEFromScrap(); TEPaste(app.urlTE); break;
            case 4: TEDelete(app.urlTE); break;
            case 5: TESetSelect(0, (*app.urlTE)->teLength, app.urlTE); break;
            }
            app.chromeDirty = true;
        }
        break;
    case kMenuGo:
        unfocusUrlBar(app);
        switch (item) {
        case 1: chromilla_engine_go_back(app.engine); break;
        case 2: chromilla_engine_go_forward(app.engine); break;
        case 3: chromilla_engine_load_home(app.engine); break;
        case 5: chromilla_engine_load_url(app.engine, "http://frogfind.com/"); break;
        case 6: chromilla_engine_load_url(app.engine, "https://68k.news/"); break;
        case 7: chromilla_engine_load_url(app.engine, "https://lite.duckduckgo.com/lite/"); break;
        case 8: chromilla_engine_load_url(app.engine, "https://example.com/"); break;
        case 9: chromilla_engine_load_url(app.engine, "https://news.ycombinator.com/"); break;
        }
        break;
    case kMenuOpts:
        switch (item) {
        case 1:
            chromilla_engine_set_adblock(app.engine, !chromilla_engine_get_adblock(app.engine));
            updateOptionsMenuChecks(app);
            app.chromeDirty = true;
            break;
        case 2:
            chromilla_engine_set_js_enabled(app.engine, !chromilla_engine_get_js_enabled(app.engine));
            updateOptionsMenuChecks(app);
            break;
        case 4:
            chromilla_engine_clear_cookies(app.engine);
            app.statusText = "Cookies cleared";
            app.chromeDirty = true;
            break;
        case 5:
            logMsg(app, "Manual log + snapshot upload requested");
            flushRemoteLog(app, true);
            uploadSnapshotNow(app);
            break;
        case 6:
            if (app.updater)
                chromilla_updater_check(app.updater);
            break;
        }
        break;
    }
    HiliteMenu(0);
}

/* ---- Scrollbar Tracking ---- */

static pascal void scrollActionProc(ControlHandle ctl, short part)
{
    if (!g_app || !g_app->engine)
        return;
    int delta = 0;
    switch (part) {
    case inUpButton:   delta = -32; break;
    case inDownButton: delta = 32; break;
    case inPageUp:     delta = -(g_app->viewH - 32); break;
    case inPageDown:   delta = (g_app->viewH - 32); break;
    default: return;
    }
    chromilla_engine_scroll_by(g_app->engine, 0, delta);
    syncScrollbar(*g_app);
    paintAndBlitIfDirty(*g_app, true);
}

/* ---- Mouse & Keyboard Event Handling ---- */

static void handleContentClick(BrowserApp &app, const EventRecord &ev)
{
    SetPort(app.win);
    Point pt = ev.where;
    GlobalToLocal(&pt);

    /* 1. Toolbar buttons */
    for (int i = 0; i < 5; ++i) {
        if (PtInRect(pt, &app.buttons[i].rect)) {
            unfocusUrlBar(app);
            switch (app.buttons[i].id) {
            case kBtnBack:   chromilla_engine_go_back(app.engine); break;
            case kBtnFwd:    chromilla_engine_go_forward(app.engine); break;
            case kBtnReload:
                if (app.isLoading) chromilla_engine_stop(app.engine);
                else chromilla_engine_reload(app.engine);
                break;
            case kBtnHome:   chromilla_engine_load_home(app.engine); break;
            case kBtnGo:     chromilla_engine_load_url(app.engine, getUrlBarText(app).c_str()); break;
            }
            return;
        }
    }

    /* 2. URL Bar click */
    if (PtInRect(pt, &app.urlBoxRect)) {
        bool wasFocused = app.urlFocused;
        focusUrlBar(app, !wasFocused);
        if (wasFocused && app.urlTE) {
            TEClick(pt, (ev.modifiers & shiftKey) != 0, app.urlTE);
        }
        drawChrome(app);
        return;
    }

    /* 3. Scrollbar click */
    ControlHandle ctl = nullptr;
    short part = FindControl(pt, app.win, &ctl);
    if (ctl && ctl == app.vscroll && part != 0) {
        if (part == inThumb) {
            if (TrackControl(ctl, pt, nullptr) != 0) {
                applyScrollbarToEngine(app);
                paintAndBlitIfDirty(app, true);
            }
        } else {
            ControlActionUPP upp = NewControlActionUPP(scrollActionProc);
            TrackControl(ctl, pt, upp);
            DisposeControlActionUPP(upp);
        }
        return;
    }

    /* 4. WebKit Viewport click */
    if (pt.v >= kToolbarH && pt.v < kToolbarH + app.viewH && pt.h >= 0 && pt.h < app.viewW) {
        unfocusUrlBar(app);

        /* Detect double-clicks using Mac OS GetDblTime() */
        unsigned long now = static_cast<unsigned long>(ev.when);
        if ((now - app.lastClickTicks) <= static_cast<unsigned long>(GetDblTime()) &&
            std::abs(pt.h - app.lastClickPt.h) <= 4 &&
            std::abs(pt.v - app.lastClickPt.v) <= 4) {
            app.clickCount = (app.clickCount % 3) + 1;
        } else {
            app.clickCount = 1;
        }
        app.lastClickTicks = now;
        app.lastClickPt = pt;

        int vx = pt.h;
        int vy = pt.v - kToolbarH;
        unsigned mods = macModsToChromilla(ev.modifiers);
        chromilla_engine_mouse_down(app.engine, vx, vy, app.clickCount, mods);

        /* Track drag until mouse release so clicks, links, buttons, and text selection work */
        while (StillDown()) {
            Point cur;
            GetMouse(&cur);
            if (cur.h != pt.h || cur.v != pt.v) {
                pt = cur;
                chromilla_engine_mouse_move(app.engine, pt.h, pt.v - kToolbarH, 1, mods);
                paintAndBlitIfDirty(app, false);
            }
            chromilla_engine_pump(app.engine);
        }
        Point upPt;
        GetMouse(&upPt);
        chromilla_engine_mouse_up(app.engine, upPt.h, upPt.v - kToolbarH, app.clickCount, mods);
        paintAndBlitIfDirty(app, true);
    }
}

static void handleKeyDown(BrowserApp &app, const EventRecord &ev)
{
    int ch = static_cast<int>(ev.message & charCodeMask);
    int keyCode = static_cast<int>((ev.message & keyCodeMask) >> 8);

    if (ev.modifiers & cmdKey) {
        long choice = MenuKey(static_cast<char>(ch));
        if (choice >> 16) {
            handleMenuCommand(app, choice);
            return;
        }
    }

    if (app.urlFocused && app.urlTE) {
        if (ch == 0x0D || ch == 0x03) { /* Return / Enter -> Navigate */
            std::string url = getUrlBarText(app);
            unfocusUrlBar(app);
            chromilla_engine_load_url(app.engine, url.c_str());
            drawChrome(app);
            return;
        }
        if (ch == 0x1B) { /* Escape -> Restore URL & blur */
            setUrlBarText(app, app.currentURL);
            unfocusUrlBar(app);
            drawChrome(app);
            return;
        }
        SetPort(app.win);
        RGBColor white = { 0xFFFF, 0xFFFF, 0xFFFF };
        RGBColor black = { 0x0000, 0x0000, 0x0000 };
        RGBForeColor(&black);
        RGBBackColor(&white);
        TEKey(static_cast<char>(ch), app.urlTE);
        return;
    }

    /* Viewport keyboard scrolling shortcuts + WebKit key forwarding */
    if (ch == 0x0B) { /* Page Up */
        chromilla_engine_scroll_by(app.engine, 0, -(app.viewH - 32));
        syncScrollbar(app);
        return;
    }
    if (ch == 0x0C) { /* Page Down */
        chromilla_engine_scroll_by(app.engine, 0, app.viewH - 32);
        syncScrollbar(app);
        return;
    }

    chromilla_engine_key_down(app.engine, ch, keyCode, macModsToChromilla(ev.modifiers));
}

} // namespace

int main()
{
    /* Expand Classic Mac OS 9 application stack by 1 MB before initializing WebKit */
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

    BrowserApp app;
    g_app = &app;
    setupMenus(app);

    /* Write Chromilla.log in the application folder + optional HTTP log server on :8080 */
    app.logFile = std::fopen("Chromilla.log", "w");
    loadRemoteLogConfig(app);
    app.httpLog = os9_http_log_start(kDebugHttpPort);
    logMsg(app, "Chromilla Stage 4 (WebKit 2.44.4) starting...");
    {
        char rbuf[160];
        std::snprintf(rbuf, sizeof(rbuf), "Remote log target: %s:%u (%s) | heap=%ldKB temp=%luKB stack=%ldKB",
                      app.remoteHost.c_str(), static_cast<unsigned>(app.remotePort),
                      app.remoteEnabled ? "auto" : "off",
                      static_cast<long>(FreeMem() / 1024),
                      static_cast<unsigned long>(os9_free_temp_mem() / 1024),
                      static_cast<long>(StackSpace() / 1024));
        logMsg(app, rbuf);
    }

    /* Clamp initial window size to screen bounds (640x460 sweet spot for OS 9 / emulators) */
    Rect scr = qd.screenBits.bounds;
    int maxW = (scr.right - scr.left) - 24;
    int maxH = (scr.bottom - scr.top) - 64;
    app.winW = std::clamp(640, kMinWinW, std::max(kMinWinW, maxW));
    app.winH = std::clamp(460, kMinWinH, std::max(kMinWinH, maxH));

    Rect wrect = { 44, 12, static_cast<short>(44 + app.winH), static_cast<short>(12 + app.winW) };
    static unsigned char kInitTitle[] = "\pChromilla - Classic Mac OS 9";
    /* procID 8 == zoomDocProc (standard resizable + zoomable Classic document window) */
    app.win = NewCWindow(nullptr, &wrect, kInitTitle, true, 8,
                         reinterpret_cast<WindowPtr>(-1L), true, 0);
    if (!app.win)
        return 1;
    SetPort(app.win);

    /* Create native scrollbar & URL TextEdit */
    Rect sbR = { static_cast<short>(kToolbarH - 1), static_cast<short>(app.winW - kScrollW),
                 static_cast<short>(app.winH - kStatusH + 1), static_cast<short>(app.winW + 1) };
    app.vscroll = NewControl(app.win, &sbR, "\p", true, 0, 0, 0, scrollBarProc, 0);

    TextFont(4);
    TextSize(9);
    Rect teInit = { 9, 130, 25, 500 };
    app.urlTE = TENew(&teInit, &teInit);

    updateLayout(app);
    drawChrome(app);

    /* Load ICU data into TempMem */
    app.statusText = "Loading icudt74b.dat (29 MB)...";
    drawChrome(app);
    std::string icuErr;
    if (!loadICUDataIntoTempMem(icuErr)) {
        app.statusText = icuErr;
        logMsg(app, icuErr.c_str());
        drawChrome(app);
        EventRecord ev;
        while (app.running) {
            if (app.httpLog) {
                os9_http_log_poll(app.httpLog);
                if (os9_http_log_quit_requested(app.httpLog))
                    break;
            }
            if (WaitNextEvent(everyEvent, &ev, 4, nullptr)) {
                if (ev.what == mouseDown || ev.what == keyDown)
                    break;
            }
        }
        return 1;
    }

    app.statusText = "Initializing WebKit 2.44.4 + JSC...";
    drawChrome(app);
    logMsg(app, "ICU loaded -> initializing WebKit 2.44.4 engine...");
    ChromillaEngineCallbacks cbs = { &app, cbOnTitle, cbOnURL, cbOnStatus, cbOnProgress, cbOnDirty, cbOnLog };
    app.engine = chromilla_engine_create(app.viewW, app.viewH, &cbs);
#ifndef CHROMILLA_GIT_SHA
#define CHROMILLA_GIT_SHA "unknown"
#endif
    app.updater = chromilla_updater_create(CHROMILLA_GIT_SHA, &app, cbUpdaterStatus, cbUpdaterLog);
    updateOptionsMenuChecks(app);

    if (app.httpLog) {
        char ip[32] = "0.0.0.0";
        os9_http_log_ip(app.httpLog, ip, sizeof(ip));
        char msg[128];
        std::snprintf(msg, sizeof(msg), "Chromilla ready (debug log: http://%s:%u/log)", ip, static_cast<unsigned>(kDebugHttpPort));
        logMsg(app, msg);
        os9_http_log_set_status(app.httpLog, 4, 1, 0, 0);
    }

    paintAndBlitIfDirty(app, true);
    drawChrome(app);

    /* Immediately flush startup diagnostics + schedule first snapshot of about:home */
    app.pendingSnapshot = true;
    app.pendingSnapTicks = static_cast<unsigned long>(TickCount()) + 20u;
    flushRemoteLog(app, true);

    /* Main cooperative event + WebKit + Open Transport loop */
    Point lastHoverPt = { -1, -1 };
    while (app.running) {
        if (app.httpLog) {
            os9_http_log_poll(app.httpLog);
            if (os9_http_log_quit_requested(app.httpLog))
                app.running = false;
        }

        int activeNet = chromilla_engine_pump(app.engine);
        paintAndBlitIfDirty(app, false);
        if (app.chromeDirty)
            drawChrome(app);

        flushRemoteLog(app, false);
        if (app.pendingSnapshot && !app.isLoading && app.remoteSnapHandle == 0) {
            unsigned long nowS = static_cast<unsigned long>(TickCount());
            if (static_cast<long>(nowS - app.pendingSnapTicks) >= 0) {
                app.pendingSnapshot = false;
                uploadSnapshotNow(app);
            }
        }

        if (app.urlFocused && app.urlTE) {
            SetPort(app.win);
            TEIdle(app.urlTE);
        }

        /* Throttle passive hover moves (max ~5 Hz & >= 4px delta) so cursor movement never stalls emu */
        if (FrontWindow() == app.win && !app.isLoading) {
            unsigned long nowT = static_cast<unsigned long>(TickCount());
            if ((nowT - app.lastHoverTicks) >= 12u) {
                SetPort(app.win);
                Point mp;
                GetMouse(&mp);
                if (std::abs(mp.h - lastHoverPt.h) >= 4 || std::abs(mp.v - lastHoverPt.v) >= 4) {
                    lastHoverPt = mp;
                    app.lastHoverTicks = nowT;
                    if (mp.v >= kToolbarH && mp.v < kToolbarH + app.viewH && mp.h >= 0 && mp.h < app.viewW) {
                        chromilla_engine_mouse_move(app.engine, mp.h, mp.v - kToolbarH, 0, 0);
                    }
                }
            }
        }

        /* Avoid 16.67ms sleep between every OT state transition when network is active */
        UInt32 sleepTicks = (activeNet > 0) ? 0u : (app.isLoading ? 1u : 4u);
        EventRecord ev;
        if (!WaitNextEvent(everyEvent, &ev, sleepTicks, nullptr))
            continue;

        switch (ev.what) {
        case mouseDown: {
            WindowPtr hitWin = nullptr;
            short part = FindWindow(ev.where, &hitWin);
            switch (part) {
            case inMenuBar:
                handleMenuCommand(app, MenuSelect(ev.where));
                break;
            case inSysWindow:
                SystemClick(&ev, hitWin);
                break;
            case inDrag:
                if (hitWin == app.win)
                    DragWindow(hitWin, ev.where, &qd.screenBits.bounds);
                break;
            case inGoAway:
                if (hitWin == app.win && TrackGoAway(hitWin, ev.where))
                    app.running = false;
                break;
            case inGrow:
                if (hitWin == app.win) {
                    Rect lim = { kMinWinH, kMinWinW, 2000, 2000 };
                    long res = GrowWindow(hitWin, ev.where, &lim);
                    if (res != 0) {
                        SizeWindow(hitWin, static_cast<short>(res & 0xFFFF), static_cast<short>(res >> 16), true);
                        updateLayout(app);
                        paintAndBlitIfDirty(app, true);
                        drawChrome(app);
                    }
                }
                break;
            case inZoomIn:
            case inZoomOut:
                if (hitWin == app.win && TrackBox(hitWin, ev.where, part)) {
                    SetPort(hitWin);
                    EraseRect(&hitWin->portRect);
                    ZoomWindow(hitWin, part, false);
                    updateLayout(app);
                    paintAndBlitIfDirty(app, true);
                    drawChrome(app);
                }
                break;
            case inContent:
                if (hitWin != FrontWindow()) {
                    SelectWindow(hitWin);
                } else if (hitWin == app.win) {
                    handleContentClick(app, ev);
                }
                break;
            }
            break;
        }
        case keyDown:
        case autoKey:
            handleKeyDown(app, ev);
            break;
        case updateEvt: {
            WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
            BeginUpdate(w);
            if (w == app.win) {
                drawChrome(app);
                blitViewport(app);
            }
            EndUpdate(w);
            break;
        }
        case activateEvt: {
            WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
            if (w == app.win) {
                bool active = (ev.modifiers & activeFlag) != 0;
                if (app.urlTE && app.urlFocused) {
                    if (active) TEActivate(app.urlTE);
                    else TEDeactivate(app.urlTE);
                }
                drawChrome(app);
            }
            break;
        }
        default:
            break;
        }
    }

    logMsg(app, "SHUTDOWN: user requested quit");
    if (app.remoteLogHandle) {
        os9_net_cancel(app.remoteLogHandle);
        app.remoteLogHandle = 0;
    }
    if (app.remoteSnapHandle) {
        os9_net_cancel(app.remoteSnapHandle);
        app.remoteSnapHandle = 0;
    }
    flushRemoteLog(app, true);
    if (app.remoteLogHandle) {
        unsigned long t0 = static_cast<unsigned long>(TickCount());
        while (app.remoteLogHandle && ((unsigned long)TickCount() - t0) < 35u) {
            os9_net_poll();
            SystemTask();
        }
    }
    if (app.updater) {
        chromilla_updater_destroy(app.updater);
        app.updater = nullptr;
    }
    if (app.engine) {
        chromilla_engine_destroy(app.engine);
        app.engine = nullptr;
    }
    if (app.urlTE) {
        TEDispose(app.urlTE);
        app.urlTE = nullptr;
    }
    if (app.gworld) {
        DisposeGWorld(app.gworld);
        app.gworld = nullptr;
    }
    if (app.win) {
        DisposeWindow(app.win);
        app.win = nullptr;
    }
    if (app.httpLog) {
        os9_http_log_stop(app.httpLog);
        app.httpLog = nullptr;
    }
    if (app.logFile) {
        std::fprintf(app.logFile, "SHUTDOWN: clean exit\r");
        std::fflush(app.logFile);
        std::fclose(app.logFile);
        app.logFile = nullptr;
    }
    return 0;
}
