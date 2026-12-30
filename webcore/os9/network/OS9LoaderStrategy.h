#pragma once

#include <wtf/text/WTFString.h>

namespace WTF {
class URL;
}

namespace WebCore {

/* Register Chromilla's PlatformStrategies (OS9LoaderStrategy, OS9MediaStrategy, OS9BlobRegistry).
 * Idempotent — safe to call from WebCoreProbe or Chromilla browser. */
void initializeOS9PlatformStrategies();

/* Shared in-memory cookie jar used by NetworkStorageSession (document.cookie)
 * and NetworkOS9 (HTTP Cookie / Set-Cookie headers). */
String os9CookieHeaderForURL(const WTF::URL& url, bool includeHttpOnly);
void os9StoreSetCookieHeader(const WTF::URL& url, const String& setCookieValue);
void os9SetCookieFromDOM(const WTF::URL& url, const String& cookieStr);
void os9DeleteCookie(const WTF::URL& url, const String& name);
void os9ClearAllCookies();

} // namespace WebCore

extern "C" {
/* Advance all active Open Transport / Mbed TLS HTTP/HTTPS requests.
 * Returns number of active network requests. */
int os9_webcore_network_poll(void);
}
