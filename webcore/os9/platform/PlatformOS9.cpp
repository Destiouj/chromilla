/* Classic Mac OS 9 WebCore platform integration (Stage 3B):
 * PlatformScreen, MIMETypeRegistry, UserAgent, Theme, RenderTheme,
 * ScrollbarTheme, and minimal Accessibility stubs. */
#include "config.h"

#include "AXObjectCache.h"
#include "AccessibilityObject.h"
#include "DestinationColorSpace.h"
#include "FloatRect.h"
#include "GraphicsContext.h"
#include "MIMETypeRegistry.h"
#include "PlatformScreen.h"
#include "RenderTheme.h"
#include "Scrollbar.h"
#include "ScrollbarThemeComposite.h"
#include "Theme.h"
#include "UserAgent.h"
#include <wtf/NeverDestroyed.h>
#include <wtf/text/StringConcatenate.h>

namespace WebCore {

/* --- PlatformScreen --- */

int screenDepth(Widget*) { return 32; }
int screenDepthPerComponent(Widget*) { return 8; }
bool screenIsMonochrome(Widget*) { return false; }
bool screenHasInvertedColors() { return false; }
FloatRect screenRect(Widget*) { return { 0, 0, 1024, 768 }; }
FloatRect screenAvailableRect(Widget*) { return { 0, 20, 1024, 748 }; }
bool screenSupportsExtendedColor(Widget*) { return false; }
DestinationColorSpace screenColorSpace(Widget*) { return DestinationColorSpace::SRGB(); }

/* --- MIMETypeRegistry --- */

static const std::initializer_list<TypeExtensionPair>& os9MediaTypes()
{
    static const std::initializer_list<TypeExtensionPair> kTypes = {
        { "image/bmp"_s, "bmp"_s },
        { "text/css"_s, "css"_s },
        { "image/gif"_s, "gif"_s },
        { "text/html"_s, "htm"_s },
        { "text/html"_s, "html"_s },
        { "image/x-icon"_s, "ico"_s },
        { "image/jpeg"_s, "jpeg"_s },
        { "image/jpeg"_s, "jpg"_s },
        { "text/javascript"_s, "js"_s },
        { "text/javascript"_s, "mjs"_s },
        { "application/json"_s, "json"_s },
        { "application/pdf"_s, "pdf"_s },
        { "image/png"_s, "png"_s },
        { "application/rss+xml"_s, "rss"_s },
        { "image/svg+xml"_s, "svg"_s },
        { "text/plain"_s, "text"_s },
        { "text/plain"_s, "txt"_s },
        { "font/ttf"_s, "ttf"_s },
        { "font/otf"_s, "otf"_s },
        { "font/woff"_s, "woff"_s },
        { "image/webp"_s, "webp"_s },
        { "application/xhtml+xml"_s, "xhtml"_s },
        { "text/xml"_s, "xml"_s },
        { "text/xsl"_s, "xsl"_s },
    };
    return kTypes;
}

String MIMETypeRegistry::mimeTypeForExtension(StringView extension)
{
    for (auto& entry : os9MediaTypes()) {
        if (equalIgnoringASCIICase(extension, entry.extension))
            return entry.type;
    }
    return emptyString();
}

bool MIMETypeRegistry::isApplicationPluginMIMEType(const String&)
{
    return false;
}

String MIMETypeRegistry::preferredExtensionForMIMEType(const String& mimeType)
{
    for (auto& entry : os9MediaTypes()) {
        if (equalIgnoringASCIICase(mimeType, entry.type))
            return entry.extension;
    }
    return emptyString();
}

Vector<String> MIMETypeRegistry::extensionsForMIMEType(const String& mimeType)
{
    Vector<String> out;
    for (auto& entry : os9MediaTypes()) {
        if (equalIgnoringASCIICase(mimeType, entry.type))
            out.append(entry.extension);
    }
    return out;
}

/* --- UserAgent --- */

static String os9StandardUserAgentStatic()
{
    static NeverDestroyed<String> ua("Mozilla/5.0 (Macintosh; PPC Mac OS 9) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/17.0 Chromilla/0.5 Safari/605.1.15"_s);
    return ua;
}

String standardUserAgent(const String& applicationName, const String& applicationVersion)
{
    if (applicationName.isEmpty())
        return os9StandardUserAgentStatic();
    String version = applicationVersion.isEmpty() ? "605.1.15"_s : applicationVersion;
    return makeString(os9StandardUserAgentStatic(), ' ', applicationName, '/', version);
}

String standardUserAgentForURL(const URL&)
{
    return os9StandardUserAgentStatic();
}

/* --- Theme / RenderTheme --- */

class ThemeOS9 final : public Theme {
    friend NeverDestroyed<ThemeOS9>;
};

Theme& Theme::singleton()
{
    static NeverDestroyed<ThemeOS9> theme;
    return theme;
}

class RenderThemeOS9 final : public RenderTheme {
    friend NeverDestroyed<RenderThemeOS9>;
};

RenderTheme& RenderTheme::singleton()
{
    static NeverDestroyed<RenderThemeOS9> theme;
    return theme;
}

/* --- ScrollbarTheme (Classic Mac OS Platinum style) --- */

class ScrollbarThemeOS9 final : public ScrollbarThemeComposite {
public:
    int scrollbarThickness(ScrollbarWidth scrollbarWidth = ScrollbarWidth::Auto, ScrollbarExpansionState = ScrollbarExpansionState::Expanded) override
    {
        if (scrollbarWidth == ScrollbarWidth::None)
            return 0;
        return scrollbarWidth == ScrollbarWidth::Thin ? 9 : 14;
    }

    bool hasButtons(Scrollbar&) override { return false; }
    bool hasThumb(Scrollbar&) override { return true; }
    IntRect backButtonRect(Scrollbar&, ScrollbarPart, bool = false) override { return { }; }
    IntRect forwardButtonRect(Scrollbar&, ScrollbarPart, bool = false) override { return { }; }
    IntRect trackRect(Scrollbar& scrollbar, bool = false) override { return scrollbar.frameRect(); }

    void paintTrackBackground(GraphicsContext& context, Scrollbar& scrollbar, const IntRect& trackRect) override
    {
        context.fillRect(trackRect, scrollbar.enabled() ? SRGBA<uint8_t> { 221, 221, 221 } : SRGBA<uint8_t> { 238, 238, 238 });
    }

    void paintThumb(GraphicsContext& context, Scrollbar& scrollbar, const IntRect& thumbRect) override
    {
        if (scrollbar.enabled())
            context.fillRect(thumbRect, SRGBA<uint8_t> { 153, 153, 187 });
    }
};

ScrollbarTheme& ScrollbarTheme::nativeTheme()
{
    static NeverDestroyed<ScrollbarThemeOS9> theme;
    return theme;
}

/* --- Accessibility stubs --- */

void AXObjectCache::attachWrapper(AccessibilityObject*) { }
void AXObjectCache::detachWrapper(AXCoreObject*, AccessibilityDetachmentType) { }
void AXObjectCache::postPlatformNotification(AXCoreObject*, AXNotification) { }
void AXObjectCache::nodeTextChangePlatformNotification(AccessibilityObject*, AXTextChange, unsigned, const String&) { }
void AXObjectCache::frameLoadingEventPlatformNotification(AccessibilityObject*, AXLoadingEvent) { }
void AXObjectCache::platformHandleFocusedUIElementChanged(Node*, Node*) { }
void AXObjectCache::handleScrolledToAnchor(const Node*) { }
void AXObjectCache::platformPerformDeferredCacheUpdate() { }

void AccessibilityObject::detachPlatformWrapper(AccessibilityDetachmentType) { }
bool AccessibilityObject::accessibilityIgnoreAttachment() const { return false; }
AccessibilityObjectInclusion AccessibilityObject::accessibilityPlatformIncludesObject() const { return AccessibilityObjectInclusion::DefaultBehavior; }

} // namespace WebCore
