/* Classic Mac OS 9 WebCore/WTF platform stubs for all 83 symbols required
 * when linking WebCore + PAL + JavaScriptCore + WTF into a Mac OS 9 PEF app. */
#include "config.h"
#include <wtf/SaturatedArithmetic.h>

namespace WTF {

/* 32-bit Retro68 newlib has int32_t == long != int; define explicit <int>
 * specializations BEFORE any WebCore header instantiates them. */
template<>
std::enable_if_t<std::is_integral_v<int> && std::is_signed_v<int>, int>
saturatedSum<int>(int a, int b)
{
    return static_cast<int>(saturatedSum<int32_t>(static_cast<int32_t>(a), static_cast<int32_t>(b)));
}

template<>
int saturatedDifference<int>(int a, int b)
{
    return static_cast<int>(saturatedDifference<int32_t>(static_cast<int32_t>(a), static_cast<int32_t>(b)));
}

} // namespace WTF

#include "CertificateInfo.h"
#include "Color.h"
#include "Cookie.h"
#include "CryptoAlgorithmAESCBC.h"
#include "CryptoAlgorithmAESCFB.h"
#include "CryptoAlgorithmAESCTR.h"
#include "CryptoAlgorithmAESGCM.h"
#include "CryptoAlgorithmAESKW.h"
#include "CryptoAlgorithmECDH.h"
#include "CryptoAlgorithmECDSA.h"
#include "CryptoAlgorithmRegistry.h"
#include "CryptoKeyEC.h"
#include "CryptoKeyRSA.h"
#include "CryptoKeyRSAComponents.h"
#include "Editor.h"
#include "Element.h"
#include "GraphicsLayer.h"
#include "NetworkStorageSession.h"
#include "Pasteboard.h"
#include "PasteboardContext.h"
#include "PlatformKeyboardEvent.h"
#include "ResourceError.h"
#include "ResourceHandle.h"
#include "SameSiteInfo.h"
#include "SharedMemory.h"
#include "SynchronousLoaderClient.h"
#include "SystemFontDatabase.h"
#include "WebCorePersistentCoders.h"

#include <wtf/CPUTime.h>
#include <wtf/CompletionHandler.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/persistence/PersistentDecoder.h>
#include <wtf/persistence/PersistentEncoder.h>

#include <cstring>

namespace WTF {

double CPUTime::percentageCPUUsageSince(const CPUTime& earlier) const
{
    Seconds wall = cpuTime - earlier.cpuTime;
    if (wall <= 0_s)
        return 0.0;
    Seconds cpu = (userTime + systemTime) - (earlier.userTime + earlier.systemTime);
    return (cpu / wall) * 100.0;
}

namespace Persistence {

void Coder<WebCore::CertificateInfo>::encodeForPersistence(Encoder& encoder, const WebCore::CertificateInfo& info)
{
    encoder << static_cast<uint32_t>(info.certificateChain().size());
}

std::optional<WebCore::CertificateInfo> Coder<WebCore::CertificateInfo>::decodeForPersistence(Decoder& decoder)
{
    std::optional<uint32_t> count;
    decoder >> count;
    if (!count)
        return std::nullopt;
    return WebCore::CertificateInfo { };
}

} // namespace Persistence
} // namespace WTF

namespace WebCore {

/* --- SystemFontDatabase --- */

class SystemFontDatabaseOS9 final : public SystemFontDatabase {
    friend NeverDestroyed<SystemFontDatabaseOS9>;
};

SystemFontDatabase& SystemFontDatabase::singleton()
{
    static NeverDestroyed<SystemFontDatabaseOS9> db;
    return db;
}

void SystemFontDatabase::platformInvalidate()
{
}

SystemFontDatabase::SystemFontShorthandInfo SystemFontDatabase::platformSystemFontShorthandInfo(FontShorthand shorthand)
{
    float size = 13.0f;
    if (shorthand == FontShorthand::SmallCaption || shorthand == FontShorthand::WebkitMiniControl)
        size = 11.0f;
    return { AtomString("DejaVu Sans"_s), size, normalWeightValue() };
}

/* --- GraphicsLayer (software-only non-composited fallback) --- */

class GraphicsLayerOS9 final : public GraphicsLayer {
public:
    GraphicsLayerOS9(Type type, GraphicsLayerClient& client)
        : GraphicsLayer(type, client)
    {
    }
    void setNeedsDisplay() final { }
    void setNeedsDisplayInRect(const FloatRect&, ShouldClipToLayer = ClipToLayer) final { }
};

Ref<GraphicsLayer> GraphicsLayer::create(GraphicsLayerFactory*, GraphicsLayerClient& client, Type type)
{
    return adoptRef(*new GraphicsLayerOS9(type, client));
}

/* --- SharedMemory (fastMalloc-backed in-process buffer) --- */

RefPtr<SharedMemory> SharedMemory::allocate(size_t size)
{
    void* mem = nullptr;
    if (!tryFastMalloc(size).getValue(mem) || !mem)
        return nullptr;
    auto shm = adoptRef(*new SharedMemory);
    shm->m_size = size;
    shm->m_data = mem;
    return shm;
}

RefPtr<SharedMemory> SharedMemory::map(Handle&&, Protection)
{
    return nullptr;
}

SharedMemory::~SharedMemory()
{
    if (m_data)
        fastFree(m_data);
}

std::optional<SharedMemory::Handle> SharedMemory::createHandle(Protection)
{
    return std::nullopt;
}

/* --- PlatformKeyboardEvent --- */

OptionSet<PlatformEvent::Modifier> PlatformKeyboardEvent::currentStateOfModifierKeys()
{
    return { };
}

void PlatformKeyboardEvent::disambiguateKeyDownEvent(Type, bool)
{
}

/* --- Editor clipboard/font stubs --- */

void Editor::pasteWithPasteboard(Pasteboard*, OptionSet<PasteOption>) { }
void Editor::platformCopyFont() { }
void Editor::platformPasteFont() { }
void Editor::writeImageToPasteboard(Pasteboard&, Element&, const URL&, const String&) { }
void Editor::writeSelectionToPasteboard(Pasteboard&) { }

/* --- Pasteboard (in-memory plain-text clipboard) --- */

static String& os9ClipboardText()
{
    static NeverDestroyed<String> text;
    return text;
}

Pasteboard::Pasteboard(std::unique_ptr<PasteboardContext>&& context)
    : m_context(WTFMove(context))
{
}

std::unique_ptr<Pasteboard> Pasteboard::createForCopyAndPaste(std::unique_ptr<PasteboardContext>&& context)
{
    return makeUnique<Pasteboard>(WTFMove(context));
}

bool Pasteboard::hasData() { return !os9ClipboardText().isEmpty(); }
Vector<String> Pasteboard::typesSafeForBindings(const String&) { return hasData() ? Vector<String> { "text/plain"_s } : Vector<String> { }; }
Vector<String> Pasteboard::typesForLegacyUnsafeBindings() { return hasData() ? Vector<String> { "text/plain"_s } : Vector<String> { }; }
String Pasteboard::readOrigin() { return emptyString(); }
String Pasteboard::readString(const String&) { return os9ClipboardText(); }
String Pasteboard::readStringInCustomData(const String&) { return emptyString(); }
void Pasteboard::writeString(const String&, const String& data) { os9ClipboardText() = data; }
void Pasteboard::clear() { os9ClipboardText() = emptyString(); }
void Pasteboard::clear(const String&) { os9ClipboardText() = emptyString(); }
void Pasteboard::read(PasteboardPlainText& text, PlainTextURLReadingPolicy, std::optional<size_t>) { text.text = os9ClipboardText(); }
void Pasteboard::read(PasteboardWebContentReader&, WebContentReadingPolicy, std::optional<size_t>) { }
void Pasteboard::read(PasteboardFileReader&, std::optional<size_t>) { }
void Pasteboard::write(const Color&) { }
void Pasteboard::write(const PasteboardURL& url) { os9ClipboardText() = url.url.string(); }
void Pasteboard::writeTrustworthyWebURLsPboardType(const PasteboardURL&) { }
void Pasteboard::write(const PasteboardImage&) { }
void Pasteboard::write(const PasteboardBuffer&) { }
void Pasteboard::write(const PasteboardWebContent&) { }
void Pasteboard::writeCustomData(const Vector<PasteboardCustomData>&) { }
Pasteboard::FileContentState Pasteboard::fileContentState() { return FileContentState::NoFileOrImageData; }
bool Pasteboard::canSmartReplace() { return false; }
void Pasteboard::writeMarkup(const String& markup) { os9ClipboardText() = markup; }
void Pasteboard::writePlainText(const String& text, SmartReplaceOption) { os9ClipboardText() = text; }

/* --- SynchronousLoaderClient --- */

ResourceError SynchronousLoaderClient::platformBadResponseError()
{
    return ResourceError("OS9Network"_s, -1, URL(), "Bad response"_s);
}

void SynchronousLoaderClient::didReceiveAuthenticationChallenge(ResourceHandle* handle, const AuthenticationChallenge& challenge)
{
    if (handle)
        handle->receivedRequestToContinueWithoutCredential(challenge);
}

/* --- NetworkStorageSession minimal cookie stubs --- */

void NetworkStorageSession::setCookie(const Cookie&) { }

void NetworkStorageSession::setCookiesFromDOM(const URL&, const SameSiteInfo&, const URL&, std::optional<FrameIdentifier>, std::optional<PageIdentifier>, ApplyTrackingPrevention, const String&, ShouldRelaxThirdPartyCookieBlocking) const
{
}

void NetworkStorageSession::deleteCookie(const URL&, const String&, CompletionHandler<void()>&& completionHandler) const
{
    completionHandler();
}

void NetworkStorageSession::deleteCookiesForHostnames(const Vector<String>&, IncludeHttpOnlyCookies, ScriptWrittenCookiesOnly, CompletionHandler<void()>&& completionHandler)
{
    completionHandler();
}

bool NetworkStorageSession::getRawCookies(const URL&, const SameSiteInfo&, const URL&, std::optional<FrameIdentifier>, std::optional<PageIdentifier>, ApplyTrackingPrevention, ShouldRelaxThirdPartyCookieBlocking, Vector<Cookie>&) const
{
    return true;
}

std::pair<String, bool> NetworkStorageSession::cookiesForDOM(const URL&, const SameSiteInfo&, const URL&, std::optional<FrameIdentifier>, std::optional<PageIdentifier>, IncludeSecureCookies, ApplyTrackingPrevention, ShouldRelaxThirdPartyCookieBlocking) const
{
    return { emptyString(), false };
}

std::pair<String, bool> NetworkStorageSession::cookieRequestHeaderFieldValue(const URL&, const SameSiteInfo&, const URL&, std::optional<FrameIdentifier>, std::optional<PageIdentifier>, IncludeSecureCookies, ApplyTrackingPrevention, ShouldRelaxThirdPartyCookieBlocking) const
{
    return { emptyString(), false };
}

/* --- WebCrypto platform stubs (ENABLE_WEB_CRYPTO=0) --- */

void CryptoAlgorithmRegistry::platformRegisterAlgorithms() { }

ExceptionOr<Vector<uint8_t>> CryptoAlgorithmAESCBC::platformEncrypt(const CryptoAlgorithmAesCbcCfbParams&, const CryptoKeyAES&, const Vector<uint8_t>&, Padding) { return Exception { ExceptionCode::NotSupportedError }; }
ExceptionOr<Vector<uint8_t>> CryptoAlgorithmAESCBC::platformDecrypt(const CryptoAlgorithmAesCbcCfbParams&, const CryptoKeyAES&, const Vector<uint8_t>&, Padding) { return Exception { ExceptionCode::NotSupportedError }; }
ExceptionOr<Vector<uint8_t>> CryptoAlgorithmAESCFB::platformEncrypt(const CryptoAlgorithmAesCbcCfbParams&, const CryptoKeyAES&, const Vector<uint8_t>&) { return Exception { ExceptionCode::NotSupportedError }; }
ExceptionOr<Vector<uint8_t>> CryptoAlgorithmAESCFB::platformDecrypt(const CryptoAlgorithmAesCbcCfbParams&, const CryptoKeyAES&, const Vector<uint8_t>&) { return Exception { ExceptionCode::NotSupportedError }; }
ExceptionOr<Vector<uint8_t>> CryptoAlgorithmAESCTR::platformEncrypt(const CryptoAlgorithmAesCtrParams&, const CryptoKeyAES&, const Vector<uint8_t>&) { return Exception { ExceptionCode::NotSupportedError }; }
ExceptionOr<Vector<uint8_t>> CryptoAlgorithmAESCTR::platformDecrypt(const CryptoAlgorithmAesCtrParams&, const CryptoKeyAES&, const Vector<uint8_t>&) { return Exception { ExceptionCode::NotSupportedError }; }
ExceptionOr<Vector<uint8_t>> CryptoAlgorithmAESGCM::platformEncrypt(const CryptoAlgorithmAesGcmParams&, const CryptoKeyAES&, const Vector<uint8_t>&, bool) { return Exception { ExceptionCode::NotSupportedError }; }
ExceptionOr<Vector<uint8_t>> CryptoAlgorithmAESGCM::platformDecrypt(const CryptoAlgorithmAesGcmParams&, const CryptoKeyAES&, const Vector<uint8_t>&) { return Exception { ExceptionCode::NotSupportedError }; }
ExceptionOr<Vector<uint8_t>> CryptoAlgorithmAESKW::platformWrapKey(const CryptoKeyAES&, const Vector<uint8_t>&) { return Exception { ExceptionCode::NotSupportedError }; }
ExceptionOr<Vector<uint8_t>> CryptoAlgorithmAESKW::platformUnwrapKey(const CryptoKeyAES&, const Vector<uint8_t>&) { return Exception { ExceptionCode::NotSupportedError }; }
std::optional<Vector<uint8_t>> CryptoAlgorithmECDH::platformDeriveBits(const CryptoKeyEC&, const CryptoKeyEC&) { return std::nullopt; }
ExceptionOr<Vector<uint8_t>> CryptoAlgorithmECDSA::platformSign(const CryptoAlgorithmEcdsaParams&, const CryptoKeyEC&, const Vector<uint8_t>&) { return Exception { ExceptionCode::NotSupportedError }; }
ExceptionOr<bool> CryptoAlgorithmECDSA::platformVerify(const CryptoAlgorithmEcdsaParams&, const CryptoKeyEC&, const Vector<uint8_t>&, const Vector<uint8_t>&) { return Exception { ExceptionCode::NotSupportedError }; }

size_t CryptoKeyEC::keySizeInBits() const { return 256; }
bool CryptoKeyEC::platformSupportedCurve(NamedCurve) { return false; }
std::optional<CryptoKeyPair> CryptoKeyEC::platformGeneratePair(CryptoAlgorithmIdentifier, NamedCurve, bool, CryptoKeyUsageBitmap) { return std::nullopt; }
RefPtr<CryptoKeyEC> CryptoKeyEC::platformImportRaw(CryptoAlgorithmIdentifier, NamedCurve, Vector<uint8_t>&&, bool, CryptoKeyUsageBitmap) { return nullptr; }
RefPtr<CryptoKeyEC> CryptoKeyEC::platformImportJWKPublic(CryptoAlgorithmIdentifier, NamedCurve, Vector<uint8_t>&&, Vector<uint8_t>&&, bool, CryptoKeyUsageBitmap) { return nullptr; }
RefPtr<CryptoKeyEC> CryptoKeyEC::platformImportJWKPrivate(CryptoAlgorithmIdentifier, NamedCurve, Vector<uint8_t>&&, Vector<uint8_t>&&, Vector<uint8_t>&&, bool, CryptoKeyUsageBitmap) { return nullptr; }
RefPtr<CryptoKeyEC> CryptoKeyEC::platformImportSpki(CryptoAlgorithmIdentifier, NamedCurve, Vector<uint8_t>&&, bool, CryptoKeyUsageBitmap) { return nullptr; }
RefPtr<CryptoKeyEC> CryptoKeyEC::platformImportPkcs8(CryptoAlgorithmIdentifier, NamedCurve, Vector<uint8_t>&&, bool, CryptoKeyUsageBitmap) { return nullptr; }
Vector<uint8_t> CryptoKeyEC::platformExportRaw() const { return { }; }
bool CryptoKeyEC::platformAddFieldElements(JsonWebKey&) const { return false; }
Vector<uint8_t> CryptoKeyEC::platformExportSpki() const { return { }; }
Vector<uint8_t> CryptoKeyEC::platformExportPkcs8() const { return { }; }

RefPtr<CryptoKeyRSA> CryptoKeyRSA::create(CryptoAlgorithmIdentifier, CryptoAlgorithmIdentifier, bool, const CryptoKeyRSAComponents&, bool, CryptoKeyUsageBitmap) { return nullptr; }
bool CryptoKeyRSA::isRestrictedToHash(CryptoAlgorithmIdentifier&) const { return false; }
std::unique_ptr<CryptoKeyRSAComponents> CryptoKeyRSA::exportData() const { return nullptr; }

} // namespace WebCore
