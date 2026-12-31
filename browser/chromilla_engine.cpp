/* Chromilla WebKit 2.44.4 Browser Engine (pure WebKit/WebCore/JSC/WTF/Cairo).
 * No <Multiverse.h> — communicates with chromilla_mac.cpp via chromilla_engine.h. */
#include "config.h"
#include "chromilla_engine.h"

#include "BackForwardClient.h"
#include "BackForwardController.h"
#include "ChromeClient.h"
#include "Color.h"
#include "CookieConsentDecisionResult.h"
#include "CookieJar.h"
#include "Document.h"
#include "DocumentLoader.h"
#include "DocumentWriter.h"
#include "EmptyClients.h"
#include "EventHandler.h"
#include "FocusController.h"
#include "Font.h"
#include "FontCache.h"
#include "FontCascade.h"
#include "FontDescription.h"
#include "FormState.h"
#include "FrameLoadRequest.h"
#include "FrameLoader.h"
#include "FrameNetworkingContext.h"
#include "GraphicsContextCairo.h"
#include "HandleUserInputEventResult.h"
#include "HistoryItem.h"
#include "HitTestResult.h"
#include "IntPoint.h"
#include "IntRect.h"
#include "IntSize.h"
#include "LocalFrame.h"
#include "LocalFrameLoaderClient.h"
#include "LocalFrameView.h"
#include "MIMETypeRegistry.h"
#include "NavigationAction.h"
#include "NetworkStorageSession.h"
#include "OS9LoaderStrategy.h"
#include "Page.h"
#include "PageConfiguration.h"
#include "PlatformEvent.h"
#include "PlatformKeyboardEvent.h"
#include "PlatformMouseEvent.h"
#include "PopupMenu.h"
#include "ProcessWarming.h"
#include "ProgressTracker.h"
#include "ProgressTrackerClient.h"
#include "RemoteFrameClient.h"
#include "ResourceError.h"
#include "ResourceRequest.h"
#include "ResourceResponse.h"
#include "SearchPopupMenu.h"
#include "SecurityOrigin.h"
#include "Settings.h"
#include "SharedBuffer.h"
#include "StorageSessionProvider.h"
#include "StringWithDirection.h"
#include "SubstituteData.h"
#include "TextIndicator.h"
#include "TextRun.h"
#include "os9_blocklist.h"
#include "os9_net.h"

#include <JavaScriptCore/ConsoleTypes.h>
#include <JavaScriptCore/InitializeThreading.h>
#include <JavaScriptCore/Options.h>
#include <pal/SessionID.h>
#include <wtf/MainThread.h>
#include <wtf/RunLoop.h>
#include <wtf/Threading.h>
#include <wtf/MonotonicTime.h>
#include <wtf/URL.h>
#include <wtf/WallTime.h>
#include <wtf/text/CString.h>
#include <wtf/text/WTFString.h>

#include <cairo.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

extern "C" {
struct pixman_implementation_t;
extern pixman_implementation_t *global_implementation;
pixman_implementation_t *_pixman_choose_implementation(void);
int pixman_fill(uint32_t *bits, int stride, int bpp, int x, int y, int width, int height, uint32_t filler);
}

static void runCairoPixmanSelfTest(const ChromillaEngineCallbacks &cb)
{
    auto emit = [&](const char *msg) {
        if (cb.on_log && msg)
            cb.on_log(cb.ctx, msg);
    };
    char diag[384];
    void *beforeImp = global_implementation;
    if (!global_implementation)
        global_implementation = _pixman_choose_implementation();
    void *afterImp = global_implementation;

    constexpr int W = 128;
    constexpr int H = 40;
    std::vector<uint32_t> buf(W * H, 0xFFFFFFFFu);

    auto resetBuf = [&]() { std::fill(buf.begin(), buf.end(), 0xFFFFFFFFu); };
    auto countInk = [&](int x0, int y0, int x1, int y1) {
        int n = 0;
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x)
                if (buf[y * W + x] != 0xFFFFFFFFu)
                    ++n;
        return n;
    };

    /* 1. Raw pixman_fill (100x20 opaque red) */
    resetBuf();
    int pfOk = pixman_fill(buf.data(), W, 32, 0, 0, 100, 20, 0xFFFF0000u);
    uint32_t pfCenter = buf[10 * W + 50];
    int pfInk = countInk(0, 0, 100, 20);

    /* 2. cairo_paint (opaque blue) */
    resetBuf();
    cairo_surface_t *ts = cairo_image_surface_create_for_data(
        reinterpret_cast<unsigned char *>(buf.data()), CAIRO_FORMAT_ARGB32, W, H, W * 4);
    cairo_t *tcr = cairo_create(ts);
    cairo_set_source_rgb(tcr, 0.0, 0.5, 1.0);
    cairo_paint(tcr);
    cairo_surface_flush(ts);
    uint32_t cpCenter = buf[10 * W + 50];
    int cpStatus = static_cast<int>(cairo_status(tcr));

    /* 3. cairo_rectangle(0,0,100,20) + cairo_fill opaque red */
    resetBuf();
    cairo_set_source_rgb(tcr, 1.0, 0.0, 0.0);
    cairo_rectangle(tcr, 0, 0, 100, 20);
    cairo_fill(tcr);
    cairo_surface_flush(ts);
    uint32_t crFillCenter = buf[10 * W + 50];
    uint32_t crFillEdge = buf[10 * W + 1];
    int crFillInk = countInk(0, 0, 100, 20);

    /* 4. cairo_rectangle(0,0,100,20) + cairo_fill semi-transparent blue */
    resetBuf();
    cairo_set_source_rgba(tcr, 0.0, 0.0, 1.0, 0.5);
    cairo_rectangle(tcr, 0, 0, 100, 20);
    cairo_fill(tcr);
    cairo_surface_flush(ts);
    uint32_t crAlphaCenter = buf[10 * W + 50];
    int crAlphaInk = countInk(0, 0, 100, 20);

    /* 5. Horizontal 100px line & Vertical 30px line stroke */
    resetBuf();
    cairo_set_source_rgb(tcr, 0.0, 0.0, 0.0);
    cairo_set_line_width(tcr, 2.0);
    cairo_move_to(tcr, 4, 10);
    cairo_line_to(tcr, 104, 10);
    cairo_stroke(tcr);
    cairo_surface_flush(ts);
    int hStrokeInk = countInk(0, 0, W, H);
    uint32_t hStrokeMid = buf[10 * W + 50];

    resetBuf();
    cairo_move_to(tcr, 10, 4);
    cairo_line_to(tcr, 10, 34);
    cairo_stroke(tcr);
    cairo_surface_flush(ts);
    int vStrokeInk = countInk(0, 0, W, H);

    /* 6. Raw cairo_fill_rect of small 20x20 vs wide 100x20 */
    resetBuf();
    cairo_set_source_rgb(tcr, 0.0, 0.8, 0.0);
    cairo_rectangle(tcr, 4, 4, 20, 20);
    cairo_fill(tcr);
    cairo_surface_flush(ts);
    int smallFillInk = countInk(0, 0, W, H);

    /* 7. Cairo toy font vs WebCore FontCache + GraphicsContextCairo */
    std::snprintf(diag, sizeof(diag),
                  "DIAG pixman: before=%p after=%p pf=%d pfPx=0x%08lx pfInk=%d/2000 cpPx=0x%08lx st=%d",
                  beforeImp, afterImp, pfOk,
                  static_cast<unsigned long>(pfCenter), pfInk,
                  static_cast<unsigned long>(cpCenter), cpStatus);
    emit(diag);

    std::snprintf(diag, sizeof(diag),
                  "DIAG cairo_fill: rect100=%d/2000(mid=0x%08lx edge=0x%08lx) alpha=%d/2000(mid=0x%08lx) small20=%d/400",
                  crFillInk, static_cast<unsigned long>(crFillCenter),
                  static_cast<unsigned long>(crFillEdge), crAlphaInk,
                  static_cast<unsigned long>(crAlphaCenter), smallFillInk);
    emit(diag);

    std::snprintf(diag, sizeof(diag),
                  "DIAG cairo_stroke: hLine100=%d(mid=0x%08lx) vLine30=%d",
                  hStrokeInk, static_cast<unsigned long>(hStrokeMid), vStrokeInk);
    emit(diag);

    /* 8. WebCore FontCache + GraphicsContextCairo fillRect + drawText */
    WebCore::FontCascadeDescription fd;
    fd.setOneFamily("DejaVu Sans"_s);
    fd.setComputedSize(16.0f);
    fd.setSpecifiedSize(16.0f);
    WebCore::FontCascade fc(WTFMove(fd));
    fc.update();
    const auto &primaryFont = fc.primaryFont();
    cairo_scaled_font_t *sf = primaryFont.platformData().scaledFont();
    int sfStatus = sf ? static_cast<int>(cairo_scaled_font_status(sf)) : -1;
    cairo_font_extents_t fe { };
    if (sf)
        cairo_scaled_font_extents(sf, &fe);
    /* Split into separate snprintf calls (newlib PPC32 varargs shifts >2 mixed float/int args) */
    std::snprintf(diag, sizeof(diag),
                  "DIAG font: fam='%s' sz=%.1f sf=%p sfSt=%d spaceW=%.2f",
                  primaryFont.platformData().familyName().utf8().data(),
                  primaryFont.platformData().size(),
                  static_cast<void *>(sf), sfStatus,
                  primaryFont.spaceWidth());
    emit(diag);
    std::snprintf(diag, sizeof(diag),
                  "DIAG fontExt: fm.asc=%.2f fm.desc=%.2f",
                  primaryFont.fontMetrics().floatAscent(),
                  primaryFont.fontMetrics().floatDescent());
    emit(diag);
    std::snprintf(diag, sizeof(diag),
                  "DIAG fontExt: fe.asc=%.2f fe.desc=%.2f fe.h=%.2f",
                  fe.ascent, fe.descent, fe.height);
    emit(diag);

    resetBuf();
    {
        WebCore::GraphicsContextCairo gc(tcr);
        gc.fillRect(WebCore::FloatRect(0, 0, 100, 20), WebCore::SRGBA<uint8_t> { 0, 170, 68 });
        cairo_surface_flush(ts);
    }
    int wcFillInk = countInk(0, 0, 100, 20);
    uint32_t wcFillMid = buf[10 * W + 50];

    resetBuf();
    {
        WebCore::GraphicsContextCairo gc(tcr);
        gc.setFillColor(WebCore::Color::black);
        WebCore::TextRun run(String("HELLO 123"_s));
        gc.drawText(fc, run, WebCore::FloatPoint(4, 24));
        cairo_surface_flush(ts);
    }
    int wcTextInk = countInk(0, 0, W, H);
    int crStAfter = static_cast<int>(cairo_status(tcr));

    /* Also test raw cairo_show_glyphs using primaryFont's scaledFont */
    int rawGlyphInk = 0;
    if (sf) {
        resetBuf();
        cairo_set_source_rgb(tcr, 0.0, 0.0, 0.0);
        cairo_set_scaled_font(tcr, sf);
        cairo_glyph_t glyphs[5];
        for (int i = 0; i < 5; ++i) {
            glyphs[i].index = 36 + i; /* 'A'-'E' in typical TrueType? Just check glyph box */
            glyphs[i].x = 4 + i * 16;
            glyphs[i].y = 26;
        }
        cairo_show_glyphs(tcr, glyphs, 5);
        cairo_surface_flush(ts);
        rawGlyphInk = countInk(0, 0, W, H);
    }
    std::snprintf(diag, sizeof(diag),
                  "DIAG webcore_draw: wcFill100=%d/2000(mid=0x%08lx) wcTextInk=%d rawGlyphInk=%d crSt=%d",
                  wcFillInk, static_cast<unsigned long>(wcFillMid), wcTextInk, rawGlyphInk, crStAfter);
    emit(diag);

    cairo_destroy(tcr);
    cairo_surface_destroy(ts);
}

namespace {

static const char kHomeHTML[] = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Chromilla — Classic Mac OS 9</title>
<style>
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: "DejaVu Sans", sans-serif;
    background: #16243b;
    color: #f1f5f9;
    padding: 18px 16px;
  }
  .wrap { max-width: 600px; margin: 0 auto; }
  .hero {
    background: #1f3354;
    border: 1px solid #3b5984;
    border-radius: 6px;
    padding: 14px 16px;
    margin-bottom: 14px;
  }
  .top { display: flex; justify-content: space-between; align-items: center; margin-bottom: 6px; }
  h1 { font-size: 20px; font-weight: bold; }
  .badge {
    background: #22c55e;
    color: #052e16;
    font-size: 11px;
    font-weight: bold;
    padding: 3px 9px;
    border-radius: 4px;
  }
  .sub { font-size: 12px; color: #cbd5e1; line-height: 1.45; }
  .search-box {
    display: flex;
    gap: 8px;
    margin-top: 12px;
  }
  .search-box input[type="text"] {
    flex: 1;
    padding: 6px 9px;
    border-radius: 4px;
    border: 1px solid #94a3b8;
    font-size: 13px;
    background: #ffffff;
    color: #0f172a;
  }
  .search-box button {
    padding: 6px 13px;
    border-radius: 4px;
    border: none;
    background: #38bdf8;
    color: #0c4a6e;
    font-weight: bold;
    font-size: 13px;
    cursor: pointer;
  }
  .section-title {
    font-size: 11px;
    text-transform: uppercase;
    letter-spacing: 0.8px;
    color: #93c5fd;
    margin: 12px 0 8px 2px;
  }
  .grid {
    display: grid;
    grid-template-columns: repeat(3, 1fr);
    gap: 8px;
  }
  a.tile {
    display: block;
    text-decoration: none;
    background: #101b2e;
    border: 1px solid #334e75;
    border-radius: 6px;
    padding: 10px 11px;
    color: #f8fafc;
  }
  a.tile:hover {
    background: #1c3d5e;
    border-color: #38bdf8;
  }
  .tile-name { font-size: 13px; font-weight: bold; margin-bottom: 3px; color: #e0f2fe; }
  .tile-desc { font-size: 11px; color: #94a3b8; }
  .status-bar {
    margin-top: 14px;
    background: #0d1524;
    border: 1px solid #263854;
    border-radius: 4px;
    padding: 7px 10px;
    font-size: 11px;
    color: #fde68a;
  }
</style>
</head>
<body>
  <div class="wrap">
    <div class="hero">
      <div class="top">
        <h1>Chromilla</h1>
        <div class="badge" id="engine-badge">WebKit 2.44.4</div>
      </div>
      <p class="sub">
        Modern HTML5, CSS3, ES2023 JavaScriptCore, Cairo + HarfBuzz, Open Transport + Mbed TLS 3.6 HTTPS, and AuBL ad blocking on Classic Mac OS 9 PowerPC.
      </p>
      <form class="search-box" action="http://frogfind.com/" method="get">
        <input type="text" name="q" placeholder="Search the web via FrogFind...">
        <button type="submit">Search</button>
      </form>
    </div>

    <div class="section-title">Quick Links</div>
    <div class="grid">
      <a class="tile" href="http://frogfind.com/">
        <div class="tile-name">FrogFind</div>
        <div class="tile-desc">Retro search &amp; reader (HTTP)</div>
      </a>
      <a class="tile" href="https://68k.news/">
        <div class="tile-name">68k.news</div>
        <div class="tile-desc">Fast HTTPS headlines</div>
      </a>
      <a class="tile" href="https://example.com/">
        <div class="tile-name">Example.com</div>
        <div class="tile-desc">HTTPS TLS 1.2 sanity check</div>
      </a>
      <a class="tile" href="https://lite.duckduckgo.com/lite/">
        <div class="tile-name">DuckDuckGo Lite</div>
        <div class="tile-desc">Private HTTPS web search</div>
      </a>
      <a class="tile" href="https://news.ycombinator.com/">
        <div class="tile-name">Hacker News</div>
        <div class="tile-desc">Tech news &amp; discussions</div>
      </a>
      <a class="tile" href="https://en.m.wikipedia.org/wiki/Mac_OS_9">
        <div class="tile-name">Wikipedia: Mac OS 9</div>
        <div class="tile-desc">Modern CSS3 + images</div>
      </a>
    </div>

    <div class="status-bar" id="js-info">Checking JavaScriptCore...</div>
  </div>
  <script>
    (function() {
      const el = document.getElementById('js-info');
      el.textContent = 'JSC ES2023 ready | Viewport ' + window.innerWidth + 'x' + window.innerHeight +
        ' | Cmd-L focuses URL bar | Use scrollbars or arrow keys to scroll';
    })();
  </script>
</body>
</html>
)HTML";

static std::string htmlEscape(const std::string &in)
{
    std::string out;
    out.reserve(in.size() + 16);
    for (char c : in) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out.push_back(c); break;
        }
    }
    return out;
}

static WTF::OptionSet<WebCore::PlatformEvent::Modifier> toWebCoreModifiers(unsigned mods)
{
    WTF::OptionSet<WebCore::PlatformEvent::Modifier> out;
    if (mods & CHROMILLA_MOD_SHIFT) out.add(WebCore::PlatformEvent::Modifier::ShiftKey);
    if (mods & CHROMILLA_MOD_CTRL)  out.add(WebCore::PlatformEvent::Modifier::ControlKey);
    if (mods & CHROMILLA_MOD_ALT)   out.add(WebCore::PlatformEvent::Modifier::AltKey);
    if (mods & CHROMILLA_MOD_META)  out.add(WebCore::PlatformEvent::Modifier::MetaKey);
    return out;
}

/* ---- Concrete WebCore Client Implementations ---- */

class ChromillaStorageSessionProvider final : public WebCore::StorageSessionProvider {
public:
    static WTF::Ref<ChromillaStorageSessionProvider> create()
    {
        return WTF::adoptRef(*new ChromillaStorageSessionProvider);
    }

    WebCore::NetworkStorageSession *storageSession() const final
    {
        return m_session.get();
    }

private:
    ChromillaStorageSessionProvider()
        : m_session(makeUnique<WebCore::NetworkStorageSession>(PAL::SessionID::defaultSessionID(), nullptr))
    {
    }
    std::unique_ptr<WebCore::NetworkStorageSession> m_session;
};

class ChromillaBackForwardClient final : public WebCore::BackForwardClient {
public:
    static WTF::Ref<ChromillaBackForwardClient> create()
    {
        return WTF::adoptRef(*new ChromillaBackForwardClient);
    }

    void addItem(WTF::Ref<WebCore::HistoryItem> &&item) final
    {
        if (m_closed)
            return;
        /* Discard forward entries when navigating to a new page */
        if (m_currentIndex + 1 < static_cast<int>(m_entries.size()))
            m_entries.shrink(static_cast<size_t>(m_currentIndex + 1));
        if (m_entries.size() >= 64) {
            m_entries.remove(0);
            if (m_currentIndex > 0)
                --m_currentIndex;
        }
        m_entries.append(WTFMove(item));
        m_currentIndex = static_cast<int>(m_entries.size()) - 1;
    }

    void goToItem(WebCore::HistoryItem &item) final
    {
        for (size_t i = 0; i < m_entries.size(); ++i) {
            if (m_entries[i].ptr() == &item) {
                m_currentIndex = static_cast<int>(i);
                return;
            }
        }
    }

    WTF::RefPtr<WebCore::HistoryItem> itemAtIndex(int offset) final
    {
        if (m_currentIndex < 0)
            return nullptr;
        int idx = m_currentIndex + offset;
        if (idx < 0 || idx >= static_cast<int>(m_entries.size()))
            return nullptr;
        return m_entries[static_cast<size_t>(idx)].ptr();
    }

    unsigned backListCount() const final
    {
        return m_currentIndex > 0 ? static_cast<unsigned>(m_currentIndex) : 0u;
    }

    unsigned forwardListCount() const final
    {
        if (m_currentIndex < 0 || m_currentIndex + 1 >= static_cast<int>(m_entries.size()))
            return 0u;
        return static_cast<unsigned>(static_cast<int>(m_entries.size()) - 1 - m_currentIndex);
    }

    bool containsItem(const WebCore::HistoryItem &item) const final
    {
        for (const auto &e : m_entries) {
            if (e.ptr() == &item)
                return true;
        }
        return false;
    }

    void close() final
    {
        m_closed = true;
        m_entries.clear();
        m_currentIndex = -1;
    }

private:
    WTF::Vector<WTF::Ref<WebCore::HistoryItem>> m_entries;
    int m_currentIndex { -1 };
    bool m_closed { false };
};

class ChromillaNetworkingContext final : public WebCore::FrameNetworkingContext {
public:
    static WTF::Ref<ChromillaNetworkingContext> create(WebCore::LocalFrame *frame)
    {
        return WTF::adoptRef(*new ChromillaNetworkingContext(frame));
    }

    bool shouldClearReferrerOnHTTPSToHTTPRedirect() const final { return true; }
    WebCore::NetworkStorageSession *storageSession() const final { return nullptr; }

private:
    explicit ChromillaNetworkingContext(WebCore::LocalFrame *frame)
        : FrameNetworkingContext(frame)
    {
    }
};

} // namespace

struct ChromillaEngine {
    int width { 640 };
    int height { 420 };
    ChromillaEngineCallbacks cb { };
    WTF::RefPtr<WebCore::Page> page;
    WebCore::LocalFrame *mainFrame { nullptr };
    bool dirty { true };
    WebCore::IntRect dirtyRect;
    bool isLoading { false };
    double progress { 0.0 };
    std::string currentURL;
    std::string currentTitle;

    void markDirty()
    {
        dirty = true;
        dirtyRect = WebCore::IntRect(0, 0, width, height);
        if (cb.on_dirty)
            cb.on_dirty(cb.ctx);
    }

    void markDirtyRect(const WebCore::IntRect &r)
    {
        WebCore::IntRect clipped = WebCore::intersection(r, WebCore::IntRect(0, 0, width, height));
        if (clipped.isEmpty())
            return;
        if (!dirty) {
            dirty = true;
            dirtyRect = clipped;
        } else {
            dirtyRect.unite(clipped);
        }
        if (cb.on_dirty)
            cb.on_dirty(cb.ctx);
    }

    void emitLog(const char *msg)
    {
        if (cb.on_log && msg)
            cb.on_log(cb.ctx, msg);
    }

    void emitStatus(const char *msg)
    {
        if (cb.on_status && msg)
            cb.on_status(cb.ctx, msg);
    }

    void emitTitle(const std::string &t)
    {
        currentTitle = t;
        if (cb.on_title)
            cb.on_title(cb.ctx, currentTitle.c_str());
    }

    void emitURL(const std::string &u)
    {
        currentURL = u;
        if (cb.on_url)
            cb.on_url(cb.ctx, currentURL.c_str());
    }

    void emitProgress(double p, bool loading)
    {
        progress = p;
        isLoading = loading;
        if (cb.on_progress)
            cb.on_progress(cb.ctx, progress, loading ? 1 : 0);
    }

    void loadHTMLString(const std::string &html, const WTF::URL &baseURL)
    {
        if (!mainFrame)
            return;
        auto *docLoader = mainFrame->loader().activeDocumentLoader();
        if (!docLoader)
            return;
        docLoader->writer().setMIMEType("text/html"_s);
        docLoader->writer().setEncoding("utf-8"_s, WebCore::DocumentWriter::IsEncodingUserChosen::Yes);
        docLoader->writer().begin(baseURL);
        docLoader->writer().addData(WebCore::SharedBuffer::create(html.data(), html.size()));
        docLoader->writer().end();
        if (auto *doc = mainFrame->document())
            doc->updateLayoutIgnorePendingStylesheets();
        if (auto *view = mainFrame->view())
            view->updateLayoutAndStyleIfNeededRecursive();
        markDirty();
    }

    void showErrorPage(const std::string &failedURL, const std::string &reason)
    {
        std::string html =
            "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>Load Error</title>"
            "<style>body{font-family:'DejaVu Sans',sans-serif;background:#1e293b;color:#f8fafc;padding:28px;}"
            ".box{max-width:560px;margin:20px auto;background:#0f172a;border:1px solid #ef4444;border-radius:10px;padding:20px;}"
            "h2{color:#fca5a5;margin-bottom:8px;font-size:18px;}p{font-size:13px;line-height:1.5;margin-bottom:10px;color:#cbd5e1;}"
            "code{background:#1e293b;padding:2px 6px;border-radius:4px;color:#fde68a;}"
            "a.btn{display:inline-block;margin-top:8px;margin-right:8px;padding:7px 14px;background:#38bdf8;color:#0c4a6e;font-weight:bold;text-decoration:none;border-radius:6px;font-size:12px;}"
            "</style></head><body><div class=\"box\">"
            "<h2>Could not load page</h2>"
            "<p>URL: <code>" + htmlEscape(failedURL) + "</code></p>"
            "<p>Reason: " + htmlEscape(reason) + "</p>"
            "<a class=\"btn\" href=\"" + htmlEscape(failedURL) + "\">Try Again</a>"
            "<a class=\"btn\" href=\"about:home\">Chromilla Home</a>"
            "</div></body></html>";
        loadHTMLString(html, WTF::URL({ }, "about:error"_s));
        emitTitle("Load Error");
        emitStatus(reason.c_str());
    }
};

namespace {

static ChromillaEngine *g_log_engine = nullptr;
static void onNetLog(const char *msg)
{
    if (g_log_engine && msg)
        g_log_engine->emitLog(msg);
}

class ChromillaProgressTrackerClient final : public WebCore::ProgressTrackerClient {
public:
    explicit ChromillaProgressTrackerClient(ChromillaEngine *eng) : m_eng(eng) { }

    void progressStarted(WebCore::LocalFrame &) final
    {
        m_eng->emitProgress(0.1, true);
        m_eng->emitStatus("Loading...");
    }

    void progressEstimateChanged(WebCore::LocalFrame &frame) final
    {
        double p = frame.page() ? frame.page()->progress().estimatedProgress() : 0.5;
        m_eng->emitProgress(p, true);
        m_eng->markDirty();
    }

    void progressFinished(WebCore::LocalFrame &) final
    {
        m_eng->emitProgress(1.0, false);
        m_eng->emitStatus("Done");
        m_eng->markDirty();
    }

private:
    ChromillaEngine *m_eng;
};

class ChromillaChromeClient final : public WebCore::ChromeClient {
    WTF_MAKE_FAST_ALLOCATED;
public:
    explicit ChromillaChromeClient(ChromillaEngine *eng) : m_eng(eng) { }

    void chromeDestroyed() final { }

    void setWindowRect(const WebCore::FloatRect &) final { }
    WebCore::FloatRect windowRect() const final { return WebCore::FloatRect(0, 0, m_eng->width, m_eng->height); }
    WebCore::FloatRect pageRect() const final { return WebCore::FloatRect(0, 0, m_eng->width, m_eng->height); }

    void focus() final { }
    void unfocus() final { }
    bool canTakeFocus(WebCore::FocusDirection) const final { return true; }
    void takeFocus(WebCore::FocusDirection) final { }
    void focusedElementChanged(WebCore::Element *) final { m_eng->markDirty(); }
    void focusedFrameChanged(WebCore::Frame *) final { }

    WebCore::Page *createWindow(WebCore::LocalFrame &, const WebCore::WindowFeatures &, const WebCore::NavigationAction &action) final
    {
        if (action.url().isValid() && !action.url().isEmpty()) {
            WTF::CString u = action.url().string().utf8();
            chromilla_engine_load_url(m_eng, u.data());
        }
        return nullptr;
    }
    void show() final { }

    bool canRunModal() const final { return false; }
    void runModal() final { }

    void setToolbarsVisible(bool) final { }
    bool toolbarsVisible() const final { return true; }
    void setStatusbarVisible(bool) final { }
    bool statusbarVisible() const final { return true; }
    void setScrollbarsVisible(bool) final { }
    bool scrollbarsVisible() const final { return true; }
    void setMenubarVisible(bool) final { }
    bool menubarVisible() const final { return true; }
    void setResizable(bool) final { }

    void addMessageToConsole(JSC::MessageSource, JSC::MessageLevel, const WTF::String &msg, unsigned line, unsigned, const WTF::String &) final
    {
        WTF::CString cs = msg.utf8();
        char buf[320];
        std::snprintf(buf, sizeof(buf), "[JS:%u] %s", line, cs.data() ? cs.data() : "");
        m_eng->emitLog(buf);
    }

    bool canRunBeforeUnloadConfirmPanel() final { return false; }
    bool runBeforeUnloadConfirmPanel(const WTF::String &, WebCore::LocalFrame &) final { return true; }
    void closeWindow() final { }
    void rootFrameAdded(const WebCore::LocalFrame &) final { }
    void rootFrameRemoved(const WebCore::LocalFrame &) final { }

    void runJavaScriptAlert(WebCore::LocalFrame &, const WTF::String &msg) final
    {
        WTF::CString cs = msg.utf8();
        std::string s = std::string("Alert: ") + (cs.data() ? cs.data() : "");
        m_eng->emitStatus(s.c_str());
        m_eng->emitLog(s.c_str());
    }
    bool runJavaScriptConfirm(WebCore::LocalFrame &, const WTF::String &) final { return false; }
    bool runJavaScriptPrompt(WebCore::LocalFrame &, const WTF::String &, const WTF::String &, WTF::String &) final { return false; }

    bool selectItemWritingDirectionIsNatural() final { return false; }
    bool selectItemAlignmentFollowsMenuWritingDirection() final { return false; }
    WTF::RefPtr<WebCore::PopupMenu> createPopupMenu(WebCore::PopupMenuClient &) const final { return nullptr; }
    WTF::RefPtr<WebCore::SearchPopupMenu> createSearchPopupMenu(WebCore::PopupMenuClient &) const final { return nullptr; }

    void setStatusbarText(const WTF::String &text) final
    {
        WTF::CString cs = text.utf8();
        if (cs.data())
            m_eng->emitStatus(cs.data());
    }

    WebCore::KeyboardUIMode keyboardUIMode() final { return WebCore::KeyboardAccessDefault; }
    bool hoverSupportedByPrimaryPointingDevice() const final { return true; }
    bool hoverSupportedByAnyAvailablePointingDevice() const final { return true; }
    std::optional<WebCore::PointerCharacteristics> pointerCharacteristicsOfPrimaryPointingDevice() const final
    {
        return WebCore::PointerCharacteristics::Fine;
    }
    WTF::OptionSet<WebCore::PointerCharacteristics> pointerCharacteristicsOfAllAvailablePointingDevices() const final
    {
        return WebCore::PointerCharacteristics::Fine;
    }

    void invalidateRootView(const WebCore::IntRect &r) final { m_eng->markDirtyRect(r); }
    void invalidateContentsAndRootView(const WebCore::IntRect &r) final { m_eng->markDirtyRect(r); }
    void invalidateContentsForSlowScroll(const WebCore::IntRect &r) final { m_eng->markDirtyRect(r); }
    void scroll(const WebCore::IntSize &, const WebCore::IntRect &, const WebCore::IntRect &) final { m_eng->markDirty(); }

    WebCore::IntPoint screenToRootView(const WebCore::IntPoint &p) const final { return p; }
    WebCore::IntRect rootViewToScreen(const WebCore::IntRect &r) const final { return r; }
    WebCore::IntPoint accessibilityScreenToRootView(const WebCore::IntPoint &p) const final { return p; }
    WebCore::IntRect rootViewToAccessibilityScreen(const WebCore::IntRect &r) const final { return r; }

    void didFinishLoadingImageForElement(WebCore::HTMLImageElement &) final { m_eng->markDirty(); }
    PlatformPageClient platformPageClient() const final { return nullptr; }
    void contentsSizeChanged(WebCore::LocalFrame &, const WebCore::IntSize &) const final { m_eng->markDirty(); }
    void intrinsicContentsSizeChanged(const WebCore::IntSize &) const final { m_eng->markDirty(); }

    void mouseDidMoveOverElement(const WebCore::HitTestResult &hit, WTF::OptionSet<WebCore::PlatformEventModifier>, const WTF::String &, WebCore::TextDirection) final
    {
        WTF::URL link = hit.absoluteLinkURL();
        if (link.isValid() && !link.isEmpty()) {
            WTF::CString cs = link.string().utf8();
            m_eng->emitStatus(cs.data());
        } else if (!m_eng->isLoading) {
            m_eng->emitStatus("Ready");
        }
    }

    void print(WebCore::LocalFrame &, const WebCore::StringWithDirection &) final { }
    void exceededDatabaseQuota(WebCore::LocalFrame &, const WTF::String &, WebCore::DatabaseDetails) final { }
    void reachedMaxAppCacheSize(int64_t) final { }
    void reachedApplicationCacheOriginQuota(WebCore::SecurityOrigin &, int64_t) final { }
    void setTextIndicator(const WebCore::TextIndicatorData &) const final { }
    WebCore::DisplayRefreshMonitorFactory *displayRefreshMonitorFactory() const final { return nullptr; }
    void runOpenPanel(WebCore::LocalFrame &, WebCore::FileChooser &) final { }
    void showShareSheet(WebCore::ShareDataWithParsedURL &, WTF::CompletionHandler<void(bool)> &&cb) final { cb(false); }
    void loadIconForFiles(const WTF::Vector<WTF::String> &, WebCore::FileIconLoader &) final { }
    void elementDidFocus(WebCore::Element &, const WebCore::FocusOptions &) final { m_eng->markDirty(); }
    void elementDidBlur(WebCore::Element &) final { m_eng->markDirty(); }
    void setCursor(const WebCore::Cursor &) final { }
    void setCursorHiddenUntilMouseMoves(bool) final { }
    void scrollContainingScrollViewsToRevealRect(const WebCore::IntRect &) const final { m_eng->markDirty(); }
    void scrollMainFrameToRevealRect(const WebCore::IntRect &) const final { m_eng->markDirty(); }
    void attachRootGraphicsLayer(WebCore::LocalFrame &, WebCore::GraphicsLayer *) final { }
    void attachViewOverlayGraphicsLayer(WebCore::GraphicsLayer *) final { }
    void setNeedsOneShotDrawingSynchronization() final { m_eng->markDirty(); }
    void triggerRenderingUpdate() final { m_eng->markDirty(); }
    bool allowsAcceleratedCompositing() const final { return false; }
    void wheelEventHandlersChanged(bool) final { }
    bool isEmptyChromeClient() const final { return false; }
    void didAssociateFormControls(const WTF::Vector<WTF::RefPtr<WebCore::Element>> &, WebCore::LocalFrame &) final { }
    bool shouldNotifyOnFormChanges() final { return false; }
    WTF::RefPtr<WebCore::Icon> createIconForFiles(const WTF::Vector<WTF::String> &) final { return nullptr; }
    void requestCookieConsent(WTF::CompletionHandler<void(WebCore::CookieConsentDecisionResult)> &&cb) final
    {
        cb(WebCore::CookieConsentDecisionResult::NotSupported);
    }

private:
    ChromillaEngine *m_eng;
};

class ChromillaFrameLoaderClient final : public WebCore::LocalFrameLoaderClient {
public:
    explicit ChromillaFrameLoaderClient(ChromillaEngine *eng) : m_eng(eng) { }

    void setFrame(WebCore::LocalFrame *frame) { m_frame = frame; }

    bool hasWebView() const final { return true; }
    void makeRepresentation(WebCore::DocumentLoader *) final { }
    void forceLayoutForNonHTML() final { }
    void setCopiesOnScroll() final { }
    void detachedFromParent2() final { }
    void detachedFromParent3() final { }

    void assignIdentifierToInitialRequest(WebCore::ResourceLoaderIdentifier, WebCore::DocumentLoader *, const WebCore::ResourceRequest &) final { }
    void dispatchWillSendRequest(WebCore::DocumentLoader *, WebCore::ResourceLoaderIdentifier, WebCore::ResourceRequest &, const WebCore::ResourceResponse &) final { }
    bool shouldUseCredentialStorage(WebCore::DocumentLoader *, WebCore::ResourceLoaderIdentifier) final { return false; }
    void dispatchDidReceiveAuthenticationChallenge(WebCore::DocumentLoader *, WebCore::ResourceLoaderIdentifier, const WebCore::AuthenticationChallenge &) final { }
    void dispatchDidReceiveResponse(WebCore::DocumentLoader *, WebCore::ResourceLoaderIdentifier, const WebCore::ResourceResponse &) final { }
    void dispatchDidReceiveContentLength(WebCore::DocumentLoader *, WebCore::ResourceLoaderIdentifier, int) final { }
    void dispatchDidFinishLoading(WebCore::DocumentLoader *, WebCore::ResourceLoaderIdentifier) final { m_eng->markDirty(); }
    void dispatchDidFailLoading(WebCore::DocumentLoader *, WebCore::ResourceLoaderIdentifier, const WebCore::ResourceError &) final { }
    bool dispatchDidLoadResourceFromMemoryCache(WebCore::DocumentLoader *, const WebCore::ResourceRequest &, const WebCore::ResourceResponse &, int) final { return false; }

    void dispatchDidDispatchOnloadEvents() final { m_eng->markDirty(); }
    void dispatchDidReceiveServerRedirectForProvisionalLoad() final
    {
        if (m_frame) {
            if (auto *dl = m_frame->loader().provisionalDocumentLoader()) {
                WTF::CString u = dl->url().string().utf8();
                if (u.data() && u.length())
                    m_eng->emitURL(u.data());
            }
        }
    }
    void dispatchDidCancelClientRedirect() final { }
    void dispatchWillPerformClientRedirect(const WTF::URL &, double, WTF::WallTime, WebCore::LockBackForwardList) final { }
    void dispatchDidChangeLocationWithinPage() final
    {
        if (m_frame && m_frame->document()) {
            WTF::CString u = m_frame->document()->url().string().utf8();
            if (u.data())
                m_eng->emitURL(u.data());
        }
    }
    void dispatchDidPushStateWithinPage() final { dispatchDidChangeLocationWithinPage(); }
    void dispatchDidReplaceStateWithinPage() final { dispatchDidChangeLocationWithinPage(); }
    void dispatchDidPopStateWithinPage() final { dispatchDidChangeLocationWithinPage(); }
    void dispatchWillClose() final { }

    void dispatchDidStartProvisionalLoad() final
    {
        if (m_frame) {
            if (auto *dl = m_frame->loader().provisionalDocumentLoader()) {
                WTF::CString u = dl->url().string().utf8();
                if (u.data() && u.length()) {
                    m_eng->emitURL(u.data());
                    std::string st = std::string("Connecting to ") + u.data();
                    m_eng->emitStatus(st.c_str());
                }
            }
        }
        m_eng->emitProgress(0.15, true);
    }

    void dispatchDidReceiveTitle(const WebCore::StringWithDirection &title) final
    {
        WTF::CString cs = title.string.utf8();
        m_eng->emitTitle(cs.data() ? cs.data() : "");
    }

    void dispatchDidCommitLoad(std::optional<WebCore::HasInsecureContent>, std::optional<WebCore::UsedLegacyTLS>, std::optional<WebCore::WasPrivateRelayed>) final
    {
        if (m_frame && m_frame->document()) {
            WTF::CString u = m_frame->document()->url().string().utf8();
            if (u.data() && u.length())
                m_eng->emitURL(u.data());
        }
        m_eng->markDirty();
    }

    void dispatchDidFailProvisionalLoad(const WebCore::ResourceError &error, WebCore::WillContinueLoading, WebCore::WillInternallyHandleFailure) final
    {
        if (error.isCancellation())
            return;
        WTF::CString u = error.failingURL().string().utf8();
        WTF::CString d = error.localizedDescription().utf8();
        std::string failUrl = (u.data() && u.length()) ? u.data() : m_eng->currentURL;
        std::string reason = (d.data() && d.length()) ? d.data() : "Connection failed";
        m_eng->emitProgress(1.0, false);
        m_eng->showErrorPage(failUrl, reason);
    }

    void dispatchDidFailLoad(const WebCore::ResourceError &error) final
    {
        if (error.isCancellation())
            return;
        WTF::CString d = error.localizedDescription().utf8();
        m_eng->emitProgress(1.0, false);
        m_eng->emitStatus(d.data() ? d.data() : "Load failed");
    }

    void dispatchDidFinishDocumentLoad() final { m_eng->markDirty(); }
    void dispatchDidFinishLoad() final
    {
        m_eng->emitProgress(1.0, false);
        m_eng->emitStatus("Done");
        m_eng->markDirty();
    }
    void dispatchDidReachLayoutMilestone(WTF::OptionSet<WebCore::LayoutMilestone>) final { m_eng->markDirty(); }
    void dispatchDidReachVisuallyNonEmptyState() final { m_eng->markDirty(); }

    WebCore::LocalFrame *dispatchCreatePage(const WebCore::NavigationAction &action, WebCore::NewFrameOpenerPolicy) final
    {
        if (action.url().isValid() && !action.url().isEmpty()) {
            WTF::CString u = action.url().string().utf8();
            chromilla_engine_load_url(m_eng, u.data());
        }
        return nullptr;
    }
    void dispatchShow() final { }

    void dispatchDecidePolicyForNavigationAction(const WebCore::NavigationAction &, const WebCore::ResourceRequest &request, const WebCore::ResourceResponse &, WebCore::FormState *, const WTF::String &, uint64_t, std::optional<WebCore::HitTestResult> &&, bool, WebCore::SandboxFlags, WebCore::PolicyDecisionMode, WebCore::FramePolicyFunction &&function) final
    {
        if (request.url().string() == "about:home"_s) {
            function(WebCore::PolicyAction::Ignore);
            chromilla_engine_load_home(m_eng);
            return;
        }
        function(WebCore::PolicyAction::Use);
    }

    void dispatchDecidePolicyForNewWindowAction(const WebCore::NavigationAction &, const WebCore::ResourceRequest &request, WebCore::FormState *, const WTF::String &, std::optional<WebCore::HitTestResult> &&, WebCore::FramePolicyFunction &&function) final
    {
        function(WebCore::PolicyAction::Ignore);
        if (request.url().isValid() && !request.url().isEmpty()) {
            WTF::CString u = request.url().string().utf8();
            chromilla_engine_load_url(m_eng, u.data());
        }
    }

    void dispatchDecidePolicyForResponse(const WebCore::ResourceResponse &, const WebCore::ResourceRequest &, const WTF::String &, WebCore::FramePolicyFunction &&function) final
    {
        function(WebCore::PolicyAction::Use);
    }

    void cancelPolicyCheck() final { }
    void dispatchUnableToImplementPolicy(const WebCore::ResourceError &) final { }
    void dispatchWillSendSubmitEvent(WTF::Ref<WebCore::FormState> &&) final { }
    void dispatchWillSubmitForm(WebCore::FormState &, WTF::CompletionHandler<void()> &&completionHandler) final
    {
        completionHandler();
    }

    void revertToProvisionalState(WebCore::DocumentLoader *) final { }
    void setMainDocumentError(WebCore::DocumentLoader *, const WebCore::ResourceError &) final { }
    void setMainFrameDocumentReady(bool) final { }
    void startDownload(const WebCore::ResourceRequest &, const WTF::String &) final { }
    void willChangeTitle(WebCore::DocumentLoader *) final { }
    void didChangeTitle(WebCore::DocumentLoader *) final { }
    void willReplaceMultipartContent() final { }
    void didReplaceMultipartContent() final { }

    void committedLoad(WebCore::DocumentLoader *loader, const WebCore::SharedBuffer &data) final
    {
        if (loader)
            loader->commitData(data);
        m_eng->markDirty();
    }

    void finishedLoading(WebCore::DocumentLoader *) final
    {
        m_eng->markDirty();
    }

    void updateGlobalHistory() final { }
    void updateGlobalHistoryRedirectLinks() final { }
    bool shouldGoToHistoryItem(WebCore::HistoryItem &) const final { return true; }
    void didDisplayInsecureContent() final { }
    void didRunInsecureContent(WebCore::SecurityOrigin &) final { }

    WebCore::ResourceError cancelledError(const WebCore::ResourceRequest &r) const final
    {
        return WebCore::ResourceError("OS9Network"_s, -999, r.url(), "Cancelled"_s, WebCore::ResourceError::Type::Cancellation);
    }
    WebCore::ResourceError blockedError(const WebCore::ResourceRequest &r) const final
    {
        return WebCore::ResourceError("OS9Network"_s, -100, r.url(), "Blocked"_s, WebCore::ResourceError::Type::AccessControl);
    }
    WebCore::ResourceError blockedByContentBlockerError(const WebCore::ResourceRequest &r) const final
    {
        return WebCore::ResourceError("AuBL"_s, -101, r.url(), "Blocked by AuBL"_s, WebCore::ResourceError::Type::Cancellation);
    }
    WebCore::ResourceError cannotShowURLError(const WebCore::ResourceRequest &r) const final
    {
        return WebCore::ResourceError("OS9Network"_s, -102, r.url(), "Cannot show URL"_s);
    }
    WebCore::ResourceError interruptedForPolicyChangeError(const WebCore::ResourceRequest &r) const final
    {
        return WebCore::ResourceError("OS9Network"_s, -103, r.url(), "Interrupted"_s, WebCore::ResourceError::Type::Cancellation);
    }
    WebCore::ResourceError cannotShowMIMETypeError(const WebCore::ResourceResponse &r) const final
    {
        return WebCore::ResourceError("OS9Network"_s, -104, r.url(), "Unsupported MIME type"_s);
    }
    WebCore::ResourceError fileDoesNotExistError(const WebCore::ResourceResponse &r) const final
    {
        return WebCore::ResourceError("OS9Network"_s, -105, r.url(), "File does not exist"_s);
    }
    WebCore::ResourceError httpsUpgradeRedirectLoopError(const WebCore::ResourceRequest &r) const final
    {
        return WebCore::ResourceError("OS9Network"_s, -106, r.url(), "Redirect loop"_s);
    }
    WebCore::ResourceError httpNavigationWithHTTPSOnlyError(const WebCore::ResourceRequest &r) const final
    {
        return WebCore::ResourceError("OS9Network"_s, -107, r.url(), "HTTPS required"_s);
    }
    WebCore::ResourceError pluginWillHandleLoadError(const WebCore::ResourceResponse &r) const final
    {
        return WebCore::ResourceError("OS9Network"_s, -108, r.url(), "Plugin required"_s);
    }

    bool shouldFallBack(const WebCore::ResourceError &) const final { return false; }
    void loadStorageAccessQuirksIfNeeded() final { }

    bool canHandleRequest(const WebCore::ResourceRequest &request) const final
    {
        const auto &url = request.url();
        return url.protocolIsInHTTPFamily() || url.protocolIsFile() || url.protocolIsData() ||
               url.protocolIsAbout() || url.protocolIsBlob();
    }

    bool canShowMIMEType(const WTF::String &mimeType) const final
    {
        if (mimeType.isEmpty())
            return true;
        return WebCore::MIMETypeRegistry::canShowMIMEType(mimeType) ||
               mimeType.startsWith("text/"_s) ||
               mimeType == "application/json"_s ||
               mimeType == "application/xhtml+xml"_s;
    }

    bool canShowMIMETypeAsHTML(const WTF::String &mimeType) const final
    {
        return WebCore::MIMETypeRegistry::isSupportedNonImageMIMEType(mimeType);
    }

    bool representationExistsForURLScheme(WTF::StringView) const final { return false; }
    WTF::String generatedMIMETypeForURLScheme(WTF::StringView) const final { return WTF::emptyString(); }
    void frameLoadCompleted() final { m_eng->markDirty(); }
    void saveViewStateToItem(WebCore::HistoryItem &) final { }
    void restoreViewState() final { }
    void provisionalLoadStarted() final { }
    void didFinishLoad() final { m_eng->markDirty(); }
    void prepareForDataSourceReplacement() final { }

    WTF::Ref<WebCore::DocumentLoader> createDocumentLoader(const WebCore::ResourceRequest &request, const WebCore::SubstituteData &substituteData) final
    {
        return WebCore::DocumentLoader::create(request, substituteData);
    }

    void updateCachedDocumentLoader(WebCore::DocumentLoader &) final { }
    void setTitle(const WebCore::StringWithDirection &title, const WTF::URL &) final
    {
        WTF::CString cs = title.string.utf8();
        m_eng->emitTitle(cs.data() ? cs.data() : "");
    }

    WTF::String userAgent(const WTF::URL &) const final
    {
        return "Mozilla/5.0 (Macintosh; PPC Mac OS 9) AppleWebKit/605.1.15 (KHTML, like Gecko) Chromilla/0.6"_s;
    }

    void savePlatformDataToCachedFrame(WebCore::CachedFrame *) final { }
    void transitionToCommittedFromCachedFrame(WebCore::CachedFrame *) final { }
    void transitionToCommittedForNewPage() final
    {
        if (!m_frame)
            return;
        m_frame->createView(
            WebCore::IntSize(m_eng->width, m_eng->height),
            WebCore::Color::white,
            WebCore::IntSize(),
            WebCore::IntRect(),
            false,
            WebCore::ScrollbarMode::Auto,
            false,
            WebCore::ScrollbarMode::Auto,
            false);
        m_eng->markDirty();
    }
    void didRestoreFromBackForwardCache() final { m_eng->markDirty(); }
    bool canCachePage() const final { return false; }
    void convertMainResourceLoadToDownload(WebCore::DocumentLoader *, const WebCore::ResourceRequest &, const WebCore::ResourceResponse &) final { }
    WTF::RefPtr<WebCore::LocalFrame> createFrame(const WTF::AtomString &, WebCore::HTMLFrameOwnerElement &) final { return nullptr; }
    WTF::RefPtr<WebCore::Widget> createPlugin(WebCore::HTMLPlugInElement &, const WTF::URL &, const WTF::Vector<WTF::AtomString> &, const WTF::Vector<WTF::AtomString> &, const WTF::String &, bool) final { return nullptr; }
    void redirectDataToPlugin(WebCore::Widget &) final { }
    WebCore::ObjectContentType objectContentType(const WTF::URL &, const WTF::String &mimeType) final
    {
        if (WebCore::MIMETypeRegistry::isSupportedImageMIMEType(mimeType))
            return WebCore::ObjectContentType::Image;
        if (WebCore::MIMETypeRegistry::isSupportedNonImageMIMEType(mimeType))
            return WebCore::ObjectContentType::Frame;
        return WebCore::ObjectContentType::None;
    }
    WTF::AtomString overrideMediaType() const final { return WTF::nullAtom(); }
    void dispatchDidClearWindowObjectInWorld(WebCore::DOMWrapperWorld &) final { }
    WTF::Ref<WebCore::FrameNetworkingContext> createNetworkingContext() final
    {
        return ChromillaNetworkingContext::create(m_frame);
    }
    void prefetchDNS(const WTF::String &) final { }
    void sendH2Ping(const WTF::URL &url, WTF::CompletionHandler<void(Expected<WTF::Seconds, WebCore::ResourceError> &&)> &&cb) final
    {
        cb(makeUnexpected(WebCore::ResourceError("OS9Network"_s, -1, url, "H2 ping unsupported"_s)));
    }
    void broadcastFrameRemovalToOtherProcesses() final { }
    void broadcastMainFrameURLChangeToOtherProcesses(const WTF::URL &) final { }
    void dispatchLoadEventToOwnerElementInAnotherProcess() final { }

private:
    ChromillaEngine *m_eng;
    WebCore::LocalFrame *m_frame { nullptr };
};

static bool g_webkit_booted = false;

} // namespace

extern "C" {

ChromillaEngine *chromilla_engine_create(int view_w, int view_h, const ChromillaEngineCallbacks *cb)
{
    if (!g_webkit_booted) {
        g_webkit_booted = true;
        WTF::initialize();
        WTF::initializeMainThread();
        JSC::Options::initialize();
        JSC::Options::setOptions("useConcurrentGC=false numberOfGCMarkers=1 useParallelMarkingConstraintSolver=false collectContinuously=false");
        JSC::initialize();
        WebCore::ProcessWarming::initializeNames();
        WebCore::initializeOS9PlatformStrategies();
        os9_blocklist_init();
        os9_net_init();
    }

    auto *eng = new ChromillaEngine();
    eng->width = std::max(160, view_w);
    eng->height = std::max(120, view_h);
    if (cb)
        eng->cb = *cb;

    g_log_engine = eng;
    os9_net_set_log_fn(onNetLog);

    runCairoPixmanSelfTest(eng->cb);

    auto pageConfig = WebCore::pageConfigurationWithEmptyClients(std::nullopt, PAL::SessionID::defaultSessionID());
    pageConfig.chromeClient = makeUniqueRef<ChromillaChromeClient>(eng);
    pageConfig.backForwardClient = ChromillaBackForwardClient::create();
    pageConfig.cookieJar = WebCore::CookieJar::create(ChromillaStorageSessionProvider::create());
    pageConfig.progressTrackerClient = makeUniqueRef<ChromillaProgressTrackerClient>(eng);

    auto loaderClient = makeUniqueRef<ChromillaFrameLoaderClient>(eng);
    ChromillaFrameLoaderClient *rawLoaderClient = loaderClient.ptr();
    pageConfig.clientForMainFrame = WTF::UniqueRef<WebCore::LocalFrameLoaderClient>(WTFMove(loaderClient));

    eng->page = WebCore::Page::create(WTFMove(pageConfig));
    eng->page->settings().setScriptEnabled(true);
    eng->page->settings().setPluginsEnabled(false);
    eng->page->settings().setAcceleratedCompositingEnabled(false);
    eng->page->settings().setJavaScriptCanOpenWindowsAutomatically(false);
    eng->page->settings().setLoadsImagesAutomatically(true);
    eng->page->settings().setStandardFontFamily("DejaVu Sans"_s);
    eng->page->settings().setSansSerifFontFamily("DejaVu Sans"_s);
    eng->page->settings().setSerifFontFamily("DejaVu Serif"_s);
    eng->page->settings().setFixedFontFamily("DejaVu Sans Mono"_s);
    eng->page->settings().setDefaultFontSize(14);
    eng->page->settings().setDefaultFixedFontSize(13);

    eng->mainFrame = dynamicDowncast<WebCore::LocalFrame>(eng->page->mainFrame());
    if (eng->mainFrame) {
        rawLoaderClient->setFrame(eng->mainFrame);
        eng->mainFrame->setView(WebCore::LocalFrameView::create(*eng->mainFrame, WebCore::IntSize(eng->width, eng->height)));
        eng->mainFrame->init();
        eng->mainFrame->view()->resize(eng->width, eng->height);
        eng->page->focusController().setActive(true);
        eng->page->focusController().setFocused(true);
        eng->page->focusController().setFocusedFrame(eng->mainFrame);
    }

    chromilla_engine_load_home(eng);
    return eng;
}

void chromilla_engine_destroy(ChromillaEngine *eng)
{
    if (!eng)
        return;
    eng->emitLog("SHUTDOWN: engine_destroy start");
    if (eng->mainFrame) {
        eng->mainFrame->loader().stopAllLoaders();
        eng->mainFrame = nullptr;
    }
    eng->page = nullptr;
    if (g_log_engine == eng) {
        os9_net_set_log_fn(nullptr);
        g_log_engine = nullptr;
    }
    os9_blocklist_shutdown();
    os9_net_shutdown();
    delete eng;
}

void chromilla_engine_resize(ChromillaEngine *eng, int view_w, int view_h)
{
    if (!eng)
        return;
    view_w = std::max(160, view_w);
    view_h = std::max(120, view_h);
    if (eng->width == view_w && eng->height == view_h)
        return;
    eng->width = view_w;
    eng->height = view_h;
    if (eng->mainFrame && eng->mainFrame->view()) {
        eng->mainFrame->view()->resize(eng->width, eng->height);
        eng->mainFrame->view()->updateLayoutAndStyleIfNeededRecursive();
    }
    eng->markDirty();
}

void chromilla_engine_load_home(ChromillaEngine *eng)
{
    if (!eng || !eng->mainFrame)
        return;
    eng->mainFrame->loader().stopAllLoaders();
    eng->emitURL("about:home");
    eng->emitTitle("Chromilla — Classic Mac OS 9");
    eng->emitProgress(1.0, false);
    eng->loadHTMLString(kHomeHTML, WTF::URL({ }, "about:home"_s));
    eng->emitStatus("Ready");
}

void chromilla_engine_load_url(ChromillaEngine *eng, const char *url_utf8)
{
    if (!eng || !eng->mainFrame || !url_utf8)
        return;

    std::string raw(url_utf8);
    while (!raw.empty() && (raw.front() == ' ' || raw.front() == '\t')) raw.erase(raw.begin());
    while (!raw.empty() && (raw.back() == ' ' || raw.back() == '\t' || raw.back() == '\r' || raw.back() == '\n')) raw.pop_back();
    if (raw.empty() || raw == "about:home") {
        chromilla_engine_load_home(eng);
        return;
    }
    if (raw == "about:blank") {
        eng->emitURL("about:blank");
        eng->emitTitle("Blank");
        eng->loadHTMLString("<!DOCTYPE html><html><body style='background:#fff'></body></html>", WTF::URL({ }, "about:blank"_s));
        return;
    }

    /* Auto-prepend https:// when user enters a bare domain or search phrase */
    if (raw.find("://") == std::string::npos && raw.rfind("about:", 0) != 0 && raw.rfind("data:", 0) != 0) {
        if (raw.find(' ') != std::string::npos || raw.find('.') == std::string::npos) {
            /* Bare search query -> FrogFind */
            std::string enc;
            for (unsigned char c : raw) {
                if (c == ' ') enc.push_back('+');
                else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')
                    enc.push_back(static_cast<char>(c));
                else {
                    char h[4];
                    std::snprintf(h, sizeof(h), "%%%02X", c);
                    enc += h;
                }
            }
            raw = "http://frogfind.com/?q=" + enc;
        } else {
            raw = "https://" + raw;
        }
    }

    WTF::URL target({ }, WTF::String::fromUTF8(raw.c_str()));
    if (!target.isValid()) {
        eng->showErrorPage(raw, "Invalid URL");
        return;
    }

    eng->emitURL(raw);
    WebCore::ResourceRequest req(target);
    WebCore::FrameLoadRequest flr(*eng->mainFrame, req);
    flr.setIsRequestFromClientOrUserInput();
    eng->mainFrame->loader().load(WTFMove(flr));
    eng->markDirty();
}

void chromilla_engine_go_back(ChromillaEngine *eng)
{
    if (eng && eng->page && eng->page->backForward().canGoBackOrForward(-1)) {
        eng->page->backForward().goBack();
        eng->markDirty();
    }
}

void chromilla_engine_go_forward(ChromillaEngine *eng)
{
    if (eng && eng->page && eng->page->backForward().canGoBackOrForward(1)) {
        eng->page->backForward().goForward();
        eng->markDirty();
    }
}

void chromilla_engine_reload(ChromillaEngine *eng)
{
    if (!eng || !eng->mainFrame)
        return;
    if (eng->currentURL == "about:home") {
        chromilla_engine_load_home(eng);
        return;
    }
    eng->mainFrame->loader().reload();
    eng->markDirty();
}

void chromilla_engine_stop(ChromillaEngine *eng)
{
    if (!eng || !eng->mainFrame)
        return;
    eng->mainFrame->loader().stopAllLoaders();
    eng->emitProgress(1.0, false);
    eng->emitStatus("Stopped");
    eng->markDirty();
}

int chromilla_engine_can_go_back(ChromillaEngine *eng)
{
    return (eng && eng->page && eng->page->backForward().backCount() > 0) ? 1 : 0;
}

int chromilla_engine_can_go_forward(ChromillaEngine *eng)
{
    return (eng && eng->page && eng->page->backForward().forwardCount() > 0) ? 1 : 0;
}

int chromilla_engine_is_loading(ChromillaEngine *eng)
{
    return (eng && eng->isLoading) ? 1 : 0;
}

double chromilla_engine_progress(ChromillaEngine *eng)
{
    return eng ? eng->progress : 0.0;
}

void chromilla_engine_mouse_down(ChromillaEngine *eng, int x, int y, int click_count, unsigned modifiers)
{
    if (!eng || !eng->mainFrame)
        return;
    WebCore::IntPoint pt(x, y);
    WebCore::PlatformMouseEvent ev(
        pt, pt,
        WebCore::MouseButton::Left,
        WebCore::PlatformEvent::Type::MousePressed,
        click_count > 0 ? click_count : 1,
        toWebCoreModifiers(modifiers),
        WTF::WallTime::now(),
        WebCore::ForceAtClick,
        WebCore::SyntheticClickType::NoTap);
    eng->mainFrame->eventHandler().handleMousePressEvent(ev);
    eng->markDirty();
}

void chromilla_engine_mouse_up(ChromillaEngine *eng, int x, int y, int click_count, unsigned modifiers)
{
    if (!eng || !eng->mainFrame)
        return;
    WebCore::IntPoint pt(x, y);
    WebCore::PlatformMouseEvent ev(
        pt, pt,
        WebCore::MouseButton::Left,
        WebCore::PlatformEvent::Type::MouseReleased,
        click_count > 0 ? click_count : 1,
        toWebCoreModifiers(modifiers),
        WTF::WallTime::now(),
        0.0,
        WebCore::SyntheticClickType::NoTap);
    eng->mainFrame->eventHandler().handleMouseReleaseEvent(ev);
    eng->markDirty();
}

void chromilla_engine_mouse_move(ChromillaEngine *eng, int x, int y, int button_down, unsigned modifiers)
{
    if (!eng || !eng->mainFrame)
        return;
    WebCore::IntPoint pt(x, y);
    WebCore::PlatformMouseEvent ev(
        pt, pt,
        button_down ? WebCore::MouseButton::Left : WebCore::MouseButton::None,
        WebCore::PlatformEvent::Type::MouseMoved,
        0,
        toWebCoreModifiers(modifiers),
        WTF::WallTime::now(),
        button_down ? WebCore::ForceAtClick : 0.0,
        WebCore::SyntheticClickType::NoTap);
    eng->mainFrame->eventHandler().mouseMoved(ev);
}

void chromilla_engine_key_down(ChromillaEngine *eng, int char_code, int mac_key_code, unsigned modifiers)
{
    if (!eng || !eng->mainFrame)
        return;
    (void)mac_key_code;

    auto mods = toWebCoreModifiers(modifiers);
    WTF::WallTime now = WTF::WallTime::now();

    int vk = 0;
    WTF::String keyName;
    WTF::String keyId;
    WTF::String text;
    bool sendChar = false;

    switch (char_code) {
    case 0x08: vk = 0x08; keyName = "Backspace"_s; keyId = "U+0008"_s; break;
    case 0x7F: vk = 0x2E; keyName = "Delete"_s; keyId = "U+007F"_s; break;
    case 0x09: vk = 0x09; keyName = "Tab"_s; keyId = "U+0009"_s; break;
    case 0x0D:
    case 0x03: vk = 0x0D; keyName = "Enter"_s; keyId = "Enter"_s; text = "\r"_s; sendChar = true; break;
    case 0x1B: vk = 0x1B; keyName = "Escape"_s; keyId = "U+001B"_s; break;
    case 0x1C: vk = 0x25; keyName = "ArrowLeft"_s; keyId = "Left"_s; break;
    case 0x1D: vk = 0x27; keyName = "ArrowRight"_s; keyId = "Right"_s; break;
    case 0x1E: vk = 0x26; keyName = "ArrowUp"_s; keyId = "Up"_s; break;
    case 0x1F: vk = 0x28; keyName = "ArrowDown"_s; keyId = "Down"_s; break;
    case 0x0B: vk = 0x21; keyName = "PageUp"_s; keyId = "PageUp"_s; break;
    case 0x0C: vk = 0x22; keyName = "PageDown"_s; keyId = "PageDown"_s; break;
    case 0x01: vk = 0x24; keyName = "Home"_s; keyId = "Home"_s; break;
    case 0x04: vk = 0x23; keyName = "End"_s; keyId = "End"_s; break;
    default:
        if (char_code >= 0x20 && char_code < 0x7F) {
            char buf[2] = { static_cast<char>(char_code), '\0' };
            text = WTF::String::fromLatin1(buf);
            keyName = text;
            vk = (char_code >= 'a' && char_code <= 'z') ? (char_code - 32) : char_code;
            sendChar = true;
        }
        break;
    }

    WebCore::PlatformKeyboardEvent rawDown(
        WebCore::PlatformEvent::Type::RawKeyDown,
        WTF::emptyString(), WTF::emptyString(),
        keyName, WTF::emptyString(), keyId,
        vk, false, false, false, mods, now);
    bool handled = eng->mainFrame->eventHandler().keyEvent(rawDown);

    if (sendChar && !handled) {
        WebCore::PlatformKeyboardEvent charEv(
            WebCore::PlatformEvent::Type::Char,
            text, text,
            keyName, WTF::emptyString(), keyId,
            0, false, false, false, mods, now);
        eng->mainFrame->eventHandler().keyEvent(charEv);
    }

    WebCore::PlatformKeyboardEvent keyUp(
        WebCore::PlatformEvent::Type::KeyUp,
        WTF::emptyString(), WTF::emptyString(),
        keyName, WTF::emptyString(), keyId,
        vk, false, false, false, mods, now);
    eng->mainFrame->eventHandler().keyEvent(keyUp);
    eng->markDirty();
}

void chromilla_engine_scroll_by(ChromillaEngine *eng, int dx, int dy)
{
    if (!eng || !eng->mainFrame || !eng->mainFrame->view())
        return;
    auto *view = eng->mainFrame->view();
    WebCore::IntPoint cur = view->scrollPosition();
    WebCore::IntPoint next(cur.x() + dx, cur.y() + dy);
    next = view->adjustScrollPositionWithinRange(next);
    if (next != cur) {
        view->setContentsScrollPosition(next);
        eng->markDirty();
    }
}

void chromilla_engine_scroll_to(ChromillaEngine *eng, int x, int y)
{
    if (!eng || !eng->mainFrame || !eng->mainFrame->view())
        return;
    auto *view = eng->mainFrame->view();
    WebCore::IntPoint cur = view->scrollPosition();
    WebCore::IntPoint next = view->adjustScrollPositionWithinRange(WebCore::IntPoint(x, y));
    if (next != cur) {
        view->setContentsScrollPosition(next);
        eng->markDirty();
    }
}

void chromilla_engine_get_scroll(ChromillaEngine *eng, int *scroll_y, int *content_h, int *view_h)
{
    int sy = 0, ch = 0, vh = 0;
    if (eng && eng->mainFrame && eng->mainFrame->view()) {
        auto *view = eng->mainFrame->view();
        sy = view->scrollY();
        ch = view->contentsHeight();
        vh = view->visibleHeight();
    }
    if (scroll_y) *scroll_y = sy;
    if (content_h) *content_h = ch;
    if (view_h) *view_h = vh;
}

void chromilla_engine_set_adblock(ChromillaEngine *eng, int enabled)
{
    (void)eng;
    os9_blocklist_set_enabled(enabled);
}

int chromilla_engine_get_adblock(ChromillaEngine *eng)
{
    (void)eng;
    return os9_blocklist_is_enabled();
}

unsigned chromilla_engine_blocked_count(ChromillaEngine *eng)
{
    (void)eng;
    Os9BlocklistStats st;
    os9_blocklist_get_stats(&st);
    return st.blocked;
}

void chromilla_engine_set_js_enabled(ChromillaEngine *eng, int enabled)
{
    if (eng && eng->page)
        eng->page->settings().setScriptEnabled(enabled != 0);
}

int chromilla_engine_get_js_enabled(ChromillaEngine *eng)
{
    return (eng && eng->page && eng->page->settings().isScriptEnabled()) ? 1 : 0;
}

void chromilla_engine_clear_cookies(ChromillaEngine *eng)
{
    (void)eng;
    WebCore::os9ClearAllCookies();
}

int chromilla_engine_pump(ChromillaEngine *eng)
{
    (void)eng;
    int activeNet = os9_webcore_network_poll();
    WTF::RunLoop::cycle();
    return activeNet;
}

int chromilla_engine_is_dirty(ChromillaEngine *eng)
{
    return (eng && eng->dirty) ? 1 : 0;
}

int chromilla_engine_paint(ChromillaEngine *eng, uint8_t *argb_buf, int stride_bytes,
                           int *out_x, int *out_y, int *out_w, int *out_h)
{
    if (!eng || !eng->mainFrame || !eng->mainFrame->view() || !argb_buf || !eng->dirty)
        return 0;

    auto t0 = WTF::MonotonicTime::now();
    auto *view = eng->mainFrame->view();
    if (auto *doc = eng->mainFrame->document())
        doc->updateLayoutIgnorePendingStylesheets();
    view->updateLayoutAndStyleIfNeededRecursive();
    auto tLayout = WTF::MonotonicTime::now();

    WebCore::IntRect paintRect = eng->dirtyRect;
    WebCore::IntRect fullRect(0, 0, eng->width, eng->height);
    if (paintRect.isEmpty())
        paintRect = fullRect;
    else
        paintRect.intersect(fullRect);
    if (paintRect.isEmpty()) {
        eng->dirty = false;
        return 0;
    }

    /* Clear dirty rect directly to opaque white (fast & guaranteed clean across navigations) */
    {
        int rx = paintRect.x();
        int ry = paintRect.y();
        int rw = paintRect.width();
        int rh = paintRect.height();
        for (int y = ry; y < ry + rh; ++y) {
            uint32_t *row = reinterpret_cast<uint32_t *>(argb_buf + static_cast<size_t>(y * stride_bytes));
            std::fill_n(row + rx, rw, 0xFFFFFFFFu);
        }
    }

    cairo_surface_t *surface = cairo_image_surface_create_for_data(
        argb_buf, CAIRO_FORMAT_ARGB32, eng->width, eng->height, stride_bytes);
    if (!surface)
        return 0;
    cairo_t *cr = cairo_create(surface);

    /* Clip Cairo to dirty rectangle so partial updates skip untouched pixels */
    cairo_rectangle(cr, paintRect.x(), paintRect.y(), paintRect.width(), paintRect.height());
    cairo_clip(cr);

    WebCore::GraphicsContextCairo gc(cr);
    view->paint(gc, paintRect);
    cairo_surface_flush(surface);

    auto tCairo = WTF::MonotonicTime::now();
    int layMs = static_cast<int>((tLayout - t0).milliseconds());
    int crMs = static_cast<int>((tCairo - tLayout).milliseconds());

    int surfSt = static_cast<int>(cairo_surface_status(surface));
    int crSt = static_cast<int>(cairo_status(cr));
    cairo_destroy(cr);
    cairo_surface_destroy(surface);

    /* Sample painted buffer so remote log shows timing and whether fills/text actually drew */
    static unsigned s_paintCount = 0;
    s_paintCount++;
    if (s_paintCount <= 6 || (s_paintCount % 10) == 0 || (layMs + crMs) >= 100) {
        int px0 = paintRect.x(), py0 = paintRect.y();
        int pw = paintRect.width(), ph = paintRect.height();
        int nonWhite = 0, total = 0;
        for (int y = py0; y < py0 + ph; y += 8) {
            const uint32_t *row = reinterpret_cast<const uint32_t *>(argb_buf + static_cast<size_t>(y * stride_bytes));
            for (int x = px0; x < px0 + pw; x += 8) {
                ++total;
                if (row[x] != 0xFFFFFFFFu)
                    ++nonWhite;
            }
        }
        auto pxAt = [&](int x, int y) -> unsigned long {
            x = std::clamp(x, 0, eng->width - 1);
            y = std::clamp(y, 0, eng->height - 1);
            return static_cast<unsigned long>(
                *reinterpret_cast<const uint32_t *>(argb_buf + static_cast<size_t>(y * stride_bytes) + static_cast<size_t>(x * 4)));
        };
        char pbuf[288];
        std::snprintf(pbuf, sizeof(pbuf),
                      "PERF paint #%u: lay=%dms cr=%dms rect=%d,%d %dx%d nw=%d/%d px[tl=%08lx mid=%08lx] st=%d/%d url=%s",
                      s_paintCount, layMs, crMs, px0, py0, pw, ph, nonWhite, total,
                      pxAt(px0 + 4, py0 + 4),
                      pxAt(px0 + pw / 2, py0 + ph / 2),
                      surfSt, crSt,
                      eng->currentURL.c_str());
        eng->emitLog(pbuf);
    }

    eng->dirty = false;
    eng->dirtyRect = WebCore::IntRect();
    if (out_x) *out_x = paintRect.x();
    if (out_y) *out_y = paintRect.y();
    if (out_w) *out_w = paintRect.width();
    if (out_h) *out_h = paintRect.height();
    return 1;
}

void chromilla_engine_get_page_info(ChromillaEngine *eng, char *out, int out_cap)
{
    if (!out || out_cap <= 0)
        return;
    if (!eng) {
        out[0] = '\0';
        return;
    }
    int cw = 0, ch = 0;
    if (eng->mainFrame && eng->mainFrame->view()) {
        cw = eng->mainFrame->view()->contentsWidth();
        ch = eng->mainFrame->view()->contentsHeight();
    }
    Os9BlocklistStats bs;
    os9_blocklist_get_stats(&bs);
    std::snprintf(out, static_cast<size_t>(out_cap),
                  "url=%s title=%s content=%dx%d blocked=%u/%u",
                  eng->currentURL.c_str(),
                  eng->currentTitle.c_str(),
                  cw, ch, bs.blocked, bs.checked);
}

} // extern "C"
