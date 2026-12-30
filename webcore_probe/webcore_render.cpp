/* WebCoreProbe rendering core (pure WebKit/WebCore/JSC/WTF/Cairo — no <Multiverse.h>). */
#include "config.h"
#include "webcore_render.h"

#include "BlobDataFileReference.h"
#include "BlobPart.h"
#include "BlobRegistry.h"
#include "BlobRegistryImpl.h"
#include "Document.h"
#include "DocumentLoader.h"
#include "DocumentWriter.h"
#include "Element.h"
#include "EmptyClients.h"
#include "Font.h"
#include "FontCache.h"
#include "FontDescription.h"
#include "FrameLoader.h"
#include "GraphicsContextCairo.h"
#include "IntRect.h"
#include "IntSize.h"
#include "LoaderStrategy.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "MediaStrategy.h"
#include "NodeTraversal.h"
#include "Page.h"
#include "PageConfiguration.h"
#include "PlatformStrategies.h"
#include "PolicyContainer.h"
#include "ProcessWarming.h"
#include "RenderElement.h"
#include "RenderStyle.h"
#include "RenderTreeUpdater.h"
#include "RenderView.h"
#include "ResolvedStyle.h"
#include "ResourceError.h"
#include "ResourceRequest.h"
#include "ResourceResponse.h"
#include "Settings.h"
#include "SharedBuffer.h"
#include "StyleResolveForDocument.h"
#include "StyleResolver.h"
#include "StyleScope.h"
#include "StyleTreeResolver.h"
#include "StyleUpdate.h"
#include "SubresourceLoader.h"
#include "UserAgentStyle.h"

#include <JavaScriptCore/InitializeThreading.h>
#include <JavaScriptCore/Options.h>
#include <pal/SessionID.h>
#include <wtf/CompletionHandler.h>
#include <wtf/MainThread.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/Threading.h>
#include <wtf/URL.h>

#include <cairo.h>
#include <cstdio>
#include <cstring>

namespace {

class OS9LoaderStrategy final : public WebCore::LoaderStrategy {
public:
    void loadResource(WebCore::LocalFrame&, WebCore::CachedResource&, WebCore::ResourceRequest&&, const WebCore::ResourceLoaderOptions&, WTF::CompletionHandler<void(WTF::RefPtr<WebCore::SubresourceLoader>&&)>&& completionHandler) final
    {
        completionHandler(nullptr);
    }
    void loadResourceSynchronously(WebCore::FrameLoader&, WebCore::ResourceLoaderIdentifier, const WebCore::ResourceRequest& request, WebCore::ClientCredentialPolicy, const WebCore::FetchOptions&, const WebCore::HTTPHeaderMap&, WebCore::ResourceError& error, WebCore::ResourceResponse&, WTF::Vector<uint8_t>&) final
    {
        error = WebCore::ResourceError("OS9Loader"_s, -1, request.url(), "Offline probe"_s);
    }
    void pageLoadCompleted(WebCore::Page&) final { }
    void browsingContextRemoved(WebCore::LocalFrame&) final { }
    void remove(WebCore::ResourceLoader*) final { }
    void setDefersLoading(WebCore::ResourceLoader&, bool) final { }
    void crossOriginRedirectReceived(WebCore::ResourceLoader*, const WTF::URL&) final { }
    void servePendingRequests(WebCore::ResourceLoadPriority) final { }
    void suspendPendingRequests() final { }
    void resumePendingRequests() final { }
    void startPingLoad(WebCore::LocalFrame&, WebCore::ResourceRequest&, const WebCore::HTTPHeaderMap&, const WebCore::FetchOptions&, WebCore::ContentSecurityPolicyImposition, PingLoadCompletionHandler&& completionHandler) final
    {
        if (completionHandler)
            completionHandler({ }, { });
    }
    void preconnectTo(WebCore::FrameLoader&, const WTF::URL&, WebCore::StoredCredentialsPolicy, ShouldPreconnectAsFirstParty, PreconnectCompletionHandler&& completionHandler) final
    {
        if (completionHandler)
            completionHandler({ });
    }
    void setCaptureExtraNetworkLoadMetricsEnabled(bool) final { }
    bool isOnLine() const final { return true; }
    void addOnlineStateChangeListener(WTF::Function<void(bool)>&&) final { }
    void isResourceLoadFinished(WebCore::CachedResource&, WTF::CompletionHandler<void(bool)>&& callback) final
    {
        callback(true);
    }
};

class OS9MediaStrategy final : public WebCore::MediaStrategy {
public:
    OS9MediaStrategy() = default;
    ~OS9MediaStrategy() final = default;
};

class OS9BlobRegistry final : public WebCore::BlobRegistry {
public:
    void registerInternalFileBlobURL(const WTF::URL& url, WTF::Ref<WebCore::BlobDataFileReference>&& ref, const WTF::String&, const WTF::String& contentType) final
    {
        m_impl.registerInternalFileBlobURL(url, WTFMove(ref), contentType);
    }
    void registerInternalBlobURL(const WTF::URL& url, WTF::Vector<WebCore::BlobPart>&& parts, const WTF::String& contentType) final
    {
        m_impl.registerInternalBlobURL(url, WTFMove(parts), contentType);
    }
    void registerBlobURL(const WTF::URL& url, const WTF::URL& srcURL, const WebCore::PolicyContainer& policy, const std::optional<WebCore::SecurityOriginData>& topOrigin) final
    {
        m_impl.registerBlobURL(url, srcURL, policy, topOrigin);
    }
    void registerInternalBlobURLOptionallyFileBacked(const WTF::URL& url, const WTF::URL& srcURL, WTF::RefPtr<WebCore::BlobDataFileReference>&& ref, const WTF::String& contentType) final
    {
        m_impl.registerInternalBlobURLOptionallyFileBacked(url, srcURL, WTFMove(ref), contentType, { });
    }
    void registerInternalBlobURLForSlice(const WTF::URL& url, const WTF::URL& srcURL, long long start, long long end, const WTF::String& contentType) final
    {
        m_impl.registerInternalBlobURLForSlice(url, srcURL, start, end, contentType);
    }
    void unregisterBlobURL(const WTF::URL& url, const std::optional<WebCore::SecurityOriginData>& topOrigin) final
    {
        m_impl.unregisterBlobURL(url, topOrigin);
    }
    void registerBlobURLHandle(const WTF::URL& url, const std::optional<WebCore::SecurityOriginData>& topOrigin) final
    {
        m_impl.registerBlobURLHandle(url, topOrigin);
    }
    void unregisterBlobURLHandle(const WTF::URL& url, const std::optional<WebCore::SecurityOriginData>& topOrigin) final
    {
        m_impl.unregisterBlobURLHandle(url, topOrigin);
    }
    unsigned long long blobSize(const WTF::URL& url) final
    {
        return m_impl.blobSize(url);
    }
    void writeBlobsToTemporaryFilesForIndexedDB(const WTF::Vector<WTF::String>&, WTF::CompletionHandler<void(WTF::Vector<WTF::String>&&)>&& completionHandler) final
    {
        completionHandler({ });
    }
    WebCore::BlobRegistryImpl* blobRegistryImpl() final { return &m_impl; }

private:
    WebCore::BlobRegistryImpl m_impl;
};

class OS9PlatformStrategies final : public WebCore::PlatformStrategies {
    friend class WTF::NeverDestroyed<OS9PlatformStrategies>;
public:
    static void initialize()
    {
        static WTF::NeverDestroyed<OS9PlatformStrategies> strategies;
        WebCore::setPlatformStrategies(&strategies.get());
    }

private:
    WebCore::LoaderStrategy* createLoaderStrategy() final { return &m_loaderStrategy; }
    WebCore::PasteboardStrategy* createPasteboardStrategy() final { return nullptr; }
    WebCore::MediaStrategy* createMediaStrategy() final { return &m_mediaStrategy; }
    WebCore::BlobRegistry* createBlobRegistry() final { return &m_blobRegistry; }

    OS9LoaderStrategy m_loaderStrategy;
    OS9MediaStrategy m_mediaStrategy;
    OS9BlobRegistry m_blobRegistry;
};

} // namespace

static const char kDemoHTML[] = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>Chromilla WebKit 2.44.4</title>
<style>
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: "DejaVu Sans", sans-serif;
    background: linear-gradient(135deg, #10203a 0%, #1d3e6e 55%, #2b5a8e 100%);
    color: #f4f8ff;
    width: 600px;
    height: 260px;
    padding: 12px;
    overflow: hidden;
  }
  .shell {
    background: rgba(255, 255, 255, 0.11);
    border: 1px solid rgba(255, 255, 255, 0.32);
    border-radius: 12px;
    padding: 12px 14px;
    height: 236px;
    display: flex;
    flex-direction: column;
    justify-content: space-between;
  }
  .header {
    display: flex;
    justify-content: space-between;
    align-items: center;
    border-bottom: 1px solid rgba(255, 255, 255, 0.2);
    padding-bottom: 8px;
  }
  .title { font-size: 17px; font-weight: bold; letter-spacing: 0.2px; }
  .pill {
    background: #22c55e;
    color: #052e16;
    font-size: 10px;
    font-weight: bold;
    padding: 3px 8px;
    border-radius: 999px;
  }
  .grid {
    display: grid;
    grid-template-columns: 1fr 1fr 1fr;
    gap: 8px;
    margin: 8px 0;
  }
  .card {
    background: rgba(9, 17, 32, 0.42);
    border: 1px solid rgba(147, 197, 253, 0.35);
    border-radius: 8px;
    padding: 7px 9px;
  }
  .card h3 { font-size: 10px; color: #93c5fd; margin-bottom: 3px; text-transform: uppercase; }
  .card p { font-size: 11px; color: #ffffff; line-height: 1.3; }
  .footer {
    display: flex;
    align-items: center;
    justify-content: space-between;
    background: rgba(0, 0, 0, 0.24);
    border-radius: 8px;
    padding: 6px 10px;
  }
  .js-out { font-size: 11px; color: #fde68a; }
  canvas { border-radius: 4px; background: rgba(255, 255, 255, 0.08); }
</style>
</head>
<body>
  <div class="shell">
    <div class="header">
      <div class="title">Chromilla WebCore 2.44.4 — Mac OS 9</div>
      <div class="pill" id="badge">LOADING</div>
    </div>
    <div class="grid">
      <div class="card">
        <h3>Layout</h3>
        <p>HTML5 + CSS3 Flex &amp; Grid</p>
      </div>
      <div class="card">
        <h3>Typography</h3>
        <p>HarfBuzz + FreeType: éàü</p>
      </div>
      <div class="card">
        <h3>Rasterizer</h3>
        <p>Cairo ARGB32 → QuickDraw</p>
      </div>
    </div>
    <div class="footer">
      <div class="js-out" id="js-status">Waiting for JS...</div>
      <canvas id="cv" width="110" height="32"></canvas>
    </div>
  </div>
  <script>
    (function() {
      const nums = [3, 1, 4, 1, 5, 9].toSorted();
      const sum = nums.reduce((a, b) => a + b, 0);
      document.getElementById('badge').textContent = 'WEBKIT LIVE';
      document.getElementById('js-status').textContent =
        'DOM + JSC ES2023 OK (sum=' + sum + ', nodes=' + document.querySelectorAll('.card').length + ')';
      const cv = document.getElementById('cv');
      const ctx = cv.getContext('2d');
      ctx.fillStyle = '#38bdf8';
      ctx.fillRect(4, 6, 26, 20);
      ctx.fillStyle = '#f43f5e';
      ctx.beginPath();
      ctx.arc(54, 16, 11, 0, Math.PI * 2);
      ctx.fill();
      ctx.fillStyle = '#4ade80';
      ctx.beginPath();
      ctx.moveTo(80, 26);
      ctx.lineTo(93, 5);
      ctx.lineTo(106, 26);
      ctx.closePath();
      ctx.fill();
    })();
  </script>
</body>
</html>
)HTML";

bool wc_probe_run(
    int width,
    int height,
    uint8_t *argb_buf,
    int stride_bytes,
    std::vector<WcProbeCheck> &checks_out,
    WcProbeStepFn step_cb,
    void *step_ctx)
{
    auto step = [&](const char *msg) {
        if (step_cb)
            step_cb(msg, step_ctx);
    };
    auto add_check = [&](const char *name, bool ok, const std::string &detail = "") {
        checks_out.push_back({ name, ok, detail });
    };

    step("step 2a: WTF::initialize + MainThread + JSC (sync GC) init");
    WTF::initialize();
    WTF::initializeMainThread();
    JSC::Options::initialize();
    JSC::Options::setOptions("useConcurrentGC=false numberOfGCMarkers=1 useParallelMarkingConstraintSolver=false collectContinuously=false");
    JSC::initialize();

    step("step 2b: WebCore::ProcessWarming::initializeNames() + PlatformStrategies");
    WebCore::ProcessWarming::initializeNames();
    OS9PlatformStrategies::initialize();
    add_check("webcore-init-names", true, "WTF + JSC + WebCore names & PlatformStrategies initialized");

    step("step 3a: pageConfigurationWithEmptyClients");
    auto pageConfig = WebCore::pageConfigurationWithEmptyClients(std::nullopt, PAL::SessionID::defaultSessionID());
    step("step 3b: WebCore::Page::create");
    auto page = WebCore::Page::create(WTFMove(pageConfig));
    step("step 3c: configure Page settings");
    page->settings().setScriptEnabled(true);
    page->settings().setPluginsEnabled(false);
    page->settings().setAcceleratedCompositingEnabled(false);
    page->settings().setStandardFontFamily("DejaVu Sans"_s);
    page->settings().setSansSerifFontFamily("DejaVu Sans"_s);
    page->settings().setSerifFontFamily("DejaVu Serif"_s);
    page->settings().setFixedFontFamily("DejaVu Sans Mono"_s);
    page->settings().setDefaultFontSize(14);
    page->settings().setDefaultFixedFontSize(13);

    auto *mainFrame = dynamicDowncast<WebCore::LocalFrame>(page->mainFrame());
    add_check("webcore-page-frame", mainFrame != nullptr, mainFrame ? "Page + LocalFrame created" : "null mainFrame");
    if (!mainFrame)
        return false;

    step("step 4a: LocalFrameView::create + mainFrame->init()");
    mainFrame->setView(WebCore::LocalFrameView::create(*mainFrame, WebCore::IntSize(width, height)));
    mainFrame->init();
    mainFrame->view()->resize(width, height);
    mainFrame->view()->setCanHaveScrollbars(false);

    auto &loader = mainFrame->loader();
    auto *docLoader = loader.activeDocumentLoader();
    if (!docLoader) {
        add_check("webcore-html5-parse", false, "no activeDocumentLoader");
        return false;
    }

    step("step 4b1: DocumentWriter::begin");
    docLoader->writer().setMIMEType("text/html"_s);
    docLoader->writer().setEncoding("utf-8"_s, WebCore::DocumentWriter::IsEncodingUserChosen::Yes);
    docLoader->writer().begin(WTF::URL({ }, "https://chromilla.macos9.local/"_s));
    step("step 4b2: DocumentWriter::addData (HTML5 + CSS3 + inline JS)");
    docLoader->writer().addData(WebCore::SharedBuffer::create(kDemoHTML, std::strlen(kDemoHTML)));

    if (auto *preDoc = mainFrame->document()) {
        std::string preBadge;
        if (auto el = preDoc->getElementById(AtomString("badge"_s)))
            preBadge = el->textContent().utf8().data();
        char pbuf[96];
        std::snprintf(pbuf, sizeof(pbuf), "step 4b2-post: badge='%s' title='%s'",
                      preBadge.c_str(), preDoc->title().utf8().data());
        step(pbuf);
    }

    step("step 4b2-font: FontCache::lastResortFallbackFont");
    {
        WebCore::FontDescription fd;
        fd.setComputedSize(14.0f);
        auto &fc = WebCore::FontCache::forCurrentThread();
        auto font = fc.lastResortFallbackFont(fd);
        char fbuf[96];
        std::snprintf(fbuf, sizeof(fbuf), "step 4b2-font OK: spaceW=%.1f scaled=%p",
                      static_cast<double>(font->spaceWidth()),
                      static_cast<void *>(font->platformData().scaledFont()));
        step(fbuf);
    }

    step("step 4b2-ua: UserAgentStyle::initDefaultStyleSheet()");
    WebCore::Style::UserAgentStyle::initDefaultStyleSheet();

    step("step 4b2-flush: doc->styleScope().flushPendingUpdate()");
    if (auto *preDoc = mainFrame->document())
        preDoc->styleScope().flushPendingUpdate();

    step("step 4b2-resolver: doc->styleScope().resolver()");
    if (auto *preDoc = mainFrame->document())
        (void)preDoc->styleScope().resolver();

    step("step 4b2-docstyle: Style::resolveForDocument(*doc)");
    if (auto *preDoc = mainFrame->document()) {
        auto docStyle = WebCore::Style::resolveForDocument(*preDoc);
        step("step 4b2-rvstyle: renderView->setStyle(docStyle)");
        if (auto *rv = preDoc->renderView())
            rv->setStyle(WTFMove(docStyle));

        step("step 4b2-tree: Style::TreeResolver::resolve()");
        std::unique_ptr<WebCore::Style::Update> upd;
        bool uqc = false;
        {
            WebCore::Style::TreeResolver tr(*preDoc);
            upd = tr.resolve();
            uqc = tr.hasUnresolvedQueryContainers();
        }
        char tbuf[128];
        std::snprintf(tbuf, sizeof(tbuf), "step 4b2-tree OK: size=%lu unresolvedQC=%d rv=%p",
                      static_cast<unsigned long>(upd ? upd->size() : 0),
                      uqc ? 1 : 0,
                      static_cast<void *>(preDoc->renderView()));
        step(tbuf);

        if (upd) {
            step("step 4b2-rtu: RenderTreeUpdater::commit()");
            {
                WebCore::Style::PostResolutionCallbackDisabler disabler(*preDoc);
                WebCore::RenderTreeUpdater rtu(*preDoc, disabler);
                rtu.commit(WTFMove(upd));
            }
            step("step 4b2-rtu OK!");
        }
        if (auto *de = preDoc->documentElement())
            de->invalidateStyleForSubtree();
    }

    step("step 4b2-style: doc->updateStyleIfNeeded()");
    if (auto *preDoc = mainFrame->document())
        preDoc->updateStyleIfNeeded();

    step("step 4b2-layout: doc->updateLayoutIgnorePendingStylesheets()");
    if (auto *preDoc = mainFrame->document())
        preDoc->updateLayoutIgnorePendingStylesheets();

    step("step 4b3: DocumentWriter::end");
    docLoader->writer().end();

    auto *doc = mainFrame->document();
    std::string titleStr = doc ? std::string(doc->title().utf8().data()) : "";
    bool parse_ok = (doc != nullptr && titleStr == "Chromilla WebKit 2.44.4");
    add_check("webcore-html5-parse", parse_ok, "title=\"" + titleStr + "\"");

    step("step 5: Verify inline JSC DOM execution");
    std::string badgeText;
    std::string jsText;
    if (doc) {
        if (auto el = doc->getElementById(AtomString("badge"_s)))
            badgeText = el->textContent().utf8().data();
        if (auto el = doc->getElementById(AtomString("js-status"_s)))
            jsText = el->textContent().utf8().data();
    }
    bool js_ok = (badgeText == "WEBKIT LIVE" && jsText.find("sum=23") != std::string::npos);
    add_check("webcore-dom-js-exec", js_ok, jsText.empty() ? "(empty)" : jsText);

    step("step 6: CSS3 Flexbox/Grid layout");
    if (doc)
        doc->updateLayoutIgnorePendingStylesheets();
    mainFrame->view()->updateLayoutAndStyleIfNeededRecursive();

    int layoutW = 0, layoutH = 0;
    if (auto *rv = mainFrame->contentRenderer()) {
        auto r = rv->viewRect();
        layoutW = r.width();
        layoutH = r.height();
    }
    char lbuf[64];
    std::snprintf(lbuf, sizeof(lbuf), "RenderView=%dx%d", layoutW, layoutH);
    add_check("webcore-css3-layout", layoutW == width && layoutH == height, lbuf);

    step("step 7: GraphicsContextCairo paint -> ARGB32 framebuffer");
    cairo_surface_t *surface = cairo_image_surface_create_for_data(
        argb_buf, CAIRO_FORMAT_ARGB32, width, height, stride_bytes);
    cairo_t *cr = cairo_create(surface);
    WebCore::GraphicsContextCairo gc(cr);
    mainFrame->view()->paint(gc, WebCore::IntRect(0, 0, width, height));
    cairo_surface_flush(surface);

    // Verify pixels are non-uniform (real gradient + text + shapes painted!)
    uint32_t firstPx = *reinterpret_cast<const uint32_t *>(argb_buf);
    int distinct = 0;
    for (int y = 0; y < height; y += 4) {
        const uint32_t *row = reinterpret_cast<const uint32_t *>(argb_buf + y * stride_bytes);
        for (int x = 0; x < width; x += 4) {
            if (row[x] != firstPx)
                ++distinct;
        }
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surface);

    std::snprintf(lbuf, sizeof(lbuf), "painted %dx%d, non-bg samples=%d", width, height, distinct);
    add_check("webcore-cairo-paint", distinct > 500, lbuf);

    return parse_ok && js_ok && distinct > 500;
}
