/* Classic Mac OS 9 WebCore networking backend (Stage 4):
 * Wires WebCore::ResourceHandle to os9_net (Open Transport + Mbed TLS 3.6 + zlib),
 * in-memory CookieJar, and Milla-compatible AuBL ad/tracker blocker. */
#include "config.h"

#include "DNSResolveQueue.h"
#include "FormData.h"
#include "HTTPHeaderNames.h"
#include "HTTPParsers.h"
#include "MIMETypeRegistry.h"
#include "NetworkLoadMetrics.h"
#include "NetworkStateNotifier.h"
#include "OS9LoaderStrategy.h"
#include "ResourceError.h"
#include "ResourceHandle.h"
#include "ResourceHandleClient.h"
#include "ResourceHandleInternal.h"
#include "ResourceRequest.h"
#include "ResourceResponse.h"
#include "SecurityOrigin.h"
#include "SharedBuffer.h"
#include "os9_blocklist.h"
#include "os9_net.h"

#include <wtf/HashMap.h>
#include <wtf/MonotonicTime.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/Vector.h>
#include <wtf/text/CString.h>
#include <wtf/text/StringBuilder.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace WebCore {

namespace {

constexpr uint16_t kMaxRedirects = 10;

static void parseContentTypeHeader(const String& rawCT, String& outMime, String& outCharset)
{
    outMime = extractMIMETypeFromMediaType(rawCT);
    outCharset = extractCharsetFromMediaType(rawCT).toString();
    if (outMime.isEmpty())
        outMime = "application/octet-stream"_s;
}

static String guessMimeFromURL(const URL& url)
{
    String path = url.path().toString();
    auto dot = path.reverseFind('.');
    if (dot != notFound) {
        String ext = path.substring(dot + 1).convertToASCIILowercase();
        String m = MIMETypeRegistry::mimeTypeForExtension(ext);
        if (!m.isEmpty())
            return m;
    }
    return "application/octet-stream"_s;
}

static Vector<uint8_t> flattenFormData(const FormData* formData)
{
    Vector<uint8_t> out;
    if (!formData)
        return out;
    for (const auto& elem : formData->elements()) {
        if (const auto* bytes = std::get_if<Vector<uint8_t>>(&elem.data)) {
            out.appendVector(*bytes);
        }
    }
    return out;
}

struct ActiveJob {
    Ref<ResourceHandle> handle;
    ResourceRequest currentRequest;
    bool isMainFrame { false };
    uint32_t netHandle { 0 };
    uint16_t redirectCount { 0 };
    bool cancelled { false };
    bool waitingForResponseAck { false };
    bool deferredFinish { false };
    bool deferredFailed { false };
    int deferredErrCode { 0 };
    String deferredErrMsg;
    Vector<Vector<uint8_t>> bufferedChunks;

    ActiveJob(Ref<ResourceHandle>&& h, const ResourceRequest& req, bool mainFrame)
        : handle(WTFMove(h))
        , currentRequest(req)
        , isMainFrame(mainFrame)
    {
    }
};

static HashMap<ResourceHandle*, ActiveJob*>& activeJobs()
{
    static NeverDestroyed<HashMap<ResourceHandle*, ActiveJob*>> jobs;
    return jobs.get();
}

static void destroyJob(ActiveJob* job)
{
    if (!job)
        return;
    if (job->netHandle) {
        uint32_t nh = job->netHandle;
        job->netHandle = 0;
        os9_net_cancel(nh);
    }
    activeJobs().remove(job->handle.ptr());
    delete job;
}

static bool startHop(ActiveJob* job);

static void onNetResponse(void* ctx, int statusCode, const char* statusText, const Os9NetHeader* headers, size_t headerCount)
{
    auto* job = static_cast<ActiveJob*>(ctx);
    if (!job || job->cancelled)
        return;
    auto* client = job->handle->client();
    if (!client) {
        destroyJob(job);
        return;
    }

    const URL& reqURL = job->currentRequest.url();

    String rawContentType;
    String locationHeader;
    long long contentLength = -1;

    ResourceResponse response;
    response.setURL(reqURL);
    response.setHTTPStatusCode(statusCode);
    if (statusText && statusText[0])
        response.setHTTPStatusText(String::fromLatin1(statusText));

    for (size_t i = 0; i < headerCount; ++i) {
        if (!headers[i].name || !headers[i].value)
            continue;
        String name = String::fromLatin1(headers[i].name);
        String val = String::fromLatin1(headers[i].value);
        if (equalLettersIgnoringASCIICase(name, "set-cookie"_s)) {
            os9StoreSetCookieHeader(reqURL, val);
        } else if (equalLettersIgnoringASCIICase(name, "content-type"_s)) {
            rawContentType = val;
        } else if (equalLettersIgnoringASCIICase(name, "location"_s)) {
            locationHeader = val;
        } else if (equalLettersIgnoringASCIICase(name, "content-length"_s)) {
            contentLength = std::strtoll(headers[i].value, nullptr, 10);
        }
        /* Strip Content-Encoding since os9_net already inflated gzip/deflate */
        if (equalLettersIgnoringASCIICase(name, "content-encoding"_s))
            continue;
        response.addHTTPHeaderField(name, val);
    }

    String mime, charset;
    if (!rawContentType.isEmpty()) {
        parseContentTypeHeader(rawContentType, mime, charset);
    } else {
        mime = guessMimeFromURL(reqURL);
    }
    response.setMimeType(String(mime));
    response.setTextEncodingName(String(charset));
    response.setExpectedContentLength(contentLength);

    /* Handle HTTP redirects (301, 302, 303, 307, 308) */
    if ((statusCode == 301 || statusCode == 302 || statusCode == 303 ||
         statusCode == 307 || statusCode == 308) &&
        !locationHeader.isEmpty() && job->redirectCount < kMaxRedirects) {
        URL nextURL(reqURL, locationHeader);
        if (nextURL.isValid() && (nextURL.protocolIsInHTTPFamily())) {
            /* Cancel current connection immediately so its redirect body is ignored */
            if (job->netHandle) {
                uint32_t nh = job->netHandle;
                job->netHandle = 0;
                os9_net_cancel(nh);
            }
            job->redirectCount++;

            ResourceRequest newRequest = job->currentRequest;
            newRequest.setURL(nextURL);
            newRequest.clearHTTPOrigin();
            if (statusCode == 303 || ((statusCode == 301 || statusCode == 302) && newRequest.httpMethod() == "POST"_s)) {
                newRequest.setHTTPMethod("GET"_s);
                newRequest.setHTTPBody(nullptr);
                newRequest.clearHTTPContentType();
            }

            Ref<ResourceHandle> protectedHandle = job->handle;
            client->willSendRequestAsync(protectedHandle.ptr(), WTFMove(newRequest), WTFMove(response),
                [job, protectedHandle](ResourceRequest&& approvedRequest) mutable {
                    if (activeJobs().get(protectedHandle.ptr()) != job || job->cancelled)
                        return;
                    if (approvedRequest.isNull()) {
                        destroyJob(job);
                        return;
                    }
                    job->currentRequest = WTFMove(approvedRequest);
                    if (!startHop(job)) {
                        if (auto* c = protectedHandle->client()) {
                            c->didFail(protectedHandle.ptr(),
                                ResourceError("OS9Network"_s, -1, job->currentRequest.url(), "Redirect load failed"_s));
                        }
                        destroyJob(job);
                    }
                });
            return;
        }
    }

    job->waitingForResponseAck = true;
    Ref<ResourceHandle> protectedHandle = job->handle;
    client->didReceiveResponseAsync(protectedHandle.ptr(), WTFMove(response),
        [job, protectedHandle]() mutable {
            if (activeJobs().get(protectedHandle.ptr()) != job || job->cancelled)
                return;
            job->waitingForResponseAck = false;
            auto* c = protectedHandle->client();
            if (!c) {
                destroyJob(job);
                return;
            }
            auto chunks = std::exchange(job->bufferedChunks, { });
            for (auto& chunk : chunks) {
                if (activeJobs().get(protectedHandle.ptr()) != job || job->cancelled)
                    return;
                c = protectedHandle->client();
                if (!c) {
                    destroyJob(job);
                    return;
                }
                int len = static_cast<int>(chunk.size());
                auto tb0 = WTF::MonotonicTime::now();
                c->didReceiveBuffer(protectedHandle.ptr(), SharedBuffer::create(WTFMove(chunk)), len);
                int cbMs = static_cast<int>((WTF::MonotonicTime::now() - tb0).milliseconds());
                if (cbMs >= 80) {
                    char lbuf[220];
                    CString p = job->currentRequest.url().path().toString().utf8();
                    std::snprintf(lbuf, sizeof(lbuf), "PERF cb: data=%dms bytes=%d %.80s", cbMs, len, p.data() ? p.data() : "");
                    os9_net_log_msg(lbuf);
                }
            }
            if (activeJobs().get(protectedHandle.ptr()) != job || job->cancelled)
                return;
            c = protectedHandle->client();
            if (job->deferredFailed) {
                ResourceError err("OS9Network"_s, job->deferredErrCode, job->currentRequest.url(), job->deferredErrMsg);
                destroyJob(job);
                if (c)
                    c->didFail(protectedHandle.ptr(), err);
            } else if (job->deferredFinish) {
                CString p = job->currentRequest.url().path().toString().utf8();
                destroyJob(job);
                if (c) {
                    auto tf0 = WTF::MonotonicTime::now();
                    c->didFinishLoading(protectedHandle.ptr(), { });
                    int cbMs = static_cast<int>((WTF::MonotonicTime::now() - tf0).milliseconds());
                    if (cbMs >= 80) {
                        char lbuf[220];
                        std::snprintf(lbuf, sizeof(lbuf), "PERF cb: fin_def=%dms %.80s", cbMs, p.data() ? p.data() : "");
                        os9_net_log_msg(lbuf);
                    }
                }
            }
        });
}

static void onNetData(void* ctx, const uint8_t* data, size_t len)
{
    auto* job = static_cast<ActiveJob*>(ctx);
    if (!job || job->cancelled || !data || len == 0)
        return;
    if (job->waitingForResponseAck) {
        Vector<uint8_t> copy;
        copy.append(data, len);
        job->bufferedChunks.append(WTFMove(copy));
        return;
    }
    if (auto* c = job->handle->client()) {
        Ref<ResourceHandle> protectedHandle = job->handle;
        auto tb0 = WTF::MonotonicTime::now();
        c->didReceiveBuffer(protectedHandle.ptr(), SharedBuffer::create(data, len), static_cast<int>(len));
        int cbMs = static_cast<int>((WTF::MonotonicTime::now() - tb0).milliseconds());
        if (cbMs >= 80) {
            char lbuf[220];
            CString p = job->currentRequest.url().path().toString().utf8();
            std::snprintf(lbuf, sizeof(lbuf), "PERF cb: data=%dms bytes=%lu %.80s", cbMs, (unsigned long)len, p.data() ? p.data() : "");
            os9_net_log_msg(lbuf);
        }
    }
}

static void onNetFinish(void* ctx)
{
    auto* job = static_cast<ActiveJob*>(ctx);
    if (!job)
        return;
    job->netHandle = 0;
    if (job->cancelled) {
        destroyJob(job);
        return;
    }
    if (job->waitingForResponseAck) {
        job->deferredFinish = true;
        return;
    }
    Ref<ResourceHandle> protectedHandle = job->handle;
    CString p = job->currentRequest.url().path().toString().utf8();
    auto* c = protectedHandle->client();
    destroyJob(job);
    if (c) {
        auto tf0 = WTF::MonotonicTime::now();
        c->didFinishLoading(protectedHandle.ptr(), { });
        int cbMs = static_cast<int>((WTF::MonotonicTime::now() - tf0).milliseconds());
        if (cbMs >= 80) {
            char lbuf[220];
            std::snprintf(lbuf, sizeof(lbuf), "PERF cb: fin=%dms %.80s", cbMs, p.data() ? p.data() : "");
            os9_net_log_msg(lbuf);
        }
    }
}

static void onNetError(void* ctx, int errCode, const char* msg)
{
    auto* job = static_cast<ActiveJob*>(ctx);
    if (!job)
        return;
    job->netHandle = 0;
    if (job->cancelled) {
        destroyJob(job);
        return;
    }
    String errMsg = msg ? String::fromUTF8(msg) : "Network error"_s;
    if (job->waitingForResponseAck) {
        job->deferredFailed = true;
        job->deferredErrCode = errCode;
        job->deferredErrMsg = errMsg;
        return;
    }
    Ref<ResourceHandle> protectedHandle = job->handle;
    URL failURL = job->currentRequest.url();
    auto* c = protectedHandle->client();
    destroyJob(job);
    if (c)
        c->didFail(protectedHandle.ptr(), ResourceError("OS9Network"_s, errCode, failURL, errMsg));
}

static bool startHop(ActiveJob* job)
{
    const URL& url = job->currentRequest.url();
    if (!url.protocolIsInHTTPFamily())
        return false;

    CString schemeCS = url.protocol().toString().utf8();
    CString hostCS = url.host().toString().utf8();
    if (hostCS.isNull() || hostCS.length() == 0)
        return false;

    /* AuBL Ad & Tracker Blocker check (subresources only; top-level navigations pass through) */
    bool isMain = job->isMainFrame;
    CString pageHostCS;
    if (job->currentRequest.firstPartyForCookies().isValid())
        pageHostCS = job->currentRequest.firstPartyForCookies().host().toString().utf8();
    if (os9_blocklist_should_block(hostCS.data(), pageHostCS.data(), isMain ? 1 : 0)) {
        return false;
    }

    StringBuilder pathBuilder;
    if (!url.path().isEmpty())
        pathBuilder.append(url.path());
    else
        pathBuilder.append('/');
    if (url.hasQuery())
        pathBuilder.append('?', url.query());
    CString pathCS = pathBuilder.toString().utf8();

    CString methodCS = job->currentRequest.httpMethod().utf8();
    Vector<std::pair<CString, CString>> hdrStorage;
    bool hasCookieHeader = false;
    for (const auto& kv : job->currentRequest.httpHeaderFields()) {
        if (equalLettersIgnoringASCIICase(kv.key, "cookie"_s))
            hasCookieHeader = true;
        hdrStorage.append({ kv.key.utf8(), kv.value.utf8() });
    }
    if (!hasCookieHeader) {
        String cookieVal = os9CookieHeaderForURL(url, true);
        if (!cookieVal.isEmpty())
            hdrStorage.append({ CString("Cookie"), cookieVal.utf8() });
    }

    Vector<Os9NetHeader> cHeaders;
    cHeaders.reserveInitialCapacity(hdrStorage.size());
    for (const auto& p : hdrStorage)
        cHeaders.append({ p.first.data(), p.second.data() });

    Vector<uint8_t> bodyBytes = flattenFormData(job->currentRequest.httpBody().get());

    Os9NetRequest nreq;
    std::memset(&nreq, 0, sizeof(nreq));
    nreq.method = methodCS.length() ? methodCS.data() : "GET";
    nreq.scheme = schemeCS.data();
    nreq.host = hostCS.data();
    nreq.port = url.port().value_or(0);
    nreq.path = pathCS.data();
    nreq.headers = cHeaders.isEmpty() ? nullptr : cHeaders.data();
    nreq.header_count = cHeaders.size();
    nreq.body = bodyBytes.isEmpty() ? nullptr : bodyBytes.data();
    nreq.body_len = bodyBytes.size();
    nreq.timeout_ms = 30000;

    Os9NetCallbacks cb = { job, onNetResponse, onNetData, onNetFinish, onNetError };
    uint32_t nh = os9_net_start(&nreq, &cb);
    if (!nh)
        return false;
    job->netHandle = nh;
    return true;
}

} // namespace

void NetworkStateNotifier::updateStateWithoutNotifying()
{
    m_isOnLine = true;
}

void NetworkStateNotifier::startObserving()
{
    m_isOnLine = true;
}

ResourceHandleInternal::~ResourceHandleInternal() = default;

ResourceHandle::~ResourceHandle()
{
    if (auto* job = activeJobs().take(this)) {
        job->cancelled = true;
        if (job->netHandle) {
            uint32_t nh = job->netHandle;
            job->netHandle = 0;
            os9_net_cancel(nh);
        }
        delete job;
    }
}

bool ResourceHandle::start()
{
    if (!client())
        return false;

    const URL& url = firstRequest().url();

    if (url.protocolIsFile()) {
        CString path = url.fileSystemPath().utf8();
        if (FILE* f = std::fopen(path.data(), "rb")) {
            std::fseek(f, 0, SEEK_END);
            long sz = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            Vector<uint8_t> data;
            if (sz > 0) {
                data.grow(static_cast<size_t>(sz));
                size_t got = std::fread(data.data(), 1, data.size(), f);
                data.shrink(got);
            }
            std::fclose(f);

            String mime = guessMimeFromURL(url);
            ResourceResponse response(url, mime, static_cast<long long>(data.size()),
                                      mime.startsWith("text/"_s) ? "utf-8"_s : emptyString());
            response.setHTTPStatusCode(200);
            client()->didReceiveResponseAsync(this, WTFMove(response), [protectedThis = Ref { *this }, data = WTFMove(data)]() mutable {
                if (auto* c = protectedThis->client()) {
                    if (!data.isEmpty())
                        c->didReceiveBuffer(protectedThis.ptr(), SharedBuffer::create(WTFMove(data)), static_cast<int>(data.size()));
                    c->didFinishLoading(protectedThis.ptr(), { });
                }
            });
            return true;
        }
        scheduleFailure(BlockedFailure);
        return true;
    }

    if (url.protocolIsInHTTPFamily()) {
        auto* job = new ActiveJob(Ref { *this }, firstRequest(), d->m_isMainFrameNavigation);
        activeJobs().set(this, job);
        if (!startHop(job)) {
            destroyJob(job);
            scheduleFailure(BlockedFailure);
        }
        return true;
    }

    scheduleFailure(BlockedFailure);
    return true;
}

void ResourceHandle::cancel()
{
    if (d->m_client)
        d->m_client = nullptr;
    if (auto* job = activeJobs().get(this)) {
        job->cancelled = true;
        destroyJob(job);
    }
}

void ResourceHandle::platformLoadResourceSynchronously(NetworkingContext*, const ResourceRequest& request, StoredCredentialsPolicy, SecurityOrigin*, ResourceError& error, ResourceResponse& response, Vector<uint8_t>& data)
{
    const URL& url = request.url();
    if (!url.protocolIsInHTTPFamily()) {
        error = ResourceError("OS9Network"_s, -1, url, "Unsupported URL scheme for sync load"_s);
        return;
    }

    CString schemeCS = url.protocol().toString().utf8();
    CString hostCS = url.host().toString().utf8();
    StringBuilder pathBuilder;
    if (!url.path().isEmpty())
        pathBuilder.append(url.path());
    else
        pathBuilder.append('/');
    if (url.hasQuery())
        pathBuilder.append('?', url.query());
    CString pathCS = pathBuilder.toString().utf8();

    CString methodCS = request.httpMethod().utf8();
    Vector<uint8_t> bodyBytes = flattenFormData(request.httpBody().get());

    Os9NetRequest nreq;
    std::memset(&nreq, 0, sizeof(nreq));
    nreq.method = methodCS.length() ? methodCS.data() : "GET";
    nreq.scheme = schemeCS.data();
    nreq.host = hostCS.data();
    nreq.port = url.port().value_or(0);
    nreq.path = pathCS.data();
    nreq.body = bodyBytes.isEmpty() ? nullptr : bodyBytes.data();
    nreq.body_len = bodyBytes.size();
    nreq.timeout_ms = 20000;

    uint8_t* rawBody = nullptr;
    size_t rawLen = 0;
    char ctBuf[128] = { 0 };
    char errBuf[128] = { 0 };
    int rc = os9_net_fetch_sync(&nreq, &rawBody, &rawLen, ctBuf, sizeof(ctBuf), errBuf, sizeof(errBuf));
    if (rc < 0) {
        error = ResourceError("OS9Network"_s, rc, url, String::fromUTF8(errBuf));
        return;
    }

    String mime, charset;
    if (ctBuf[0])
        parseContentTypeHeader(String::fromLatin1(ctBuf), mime, charset);
    else
        mime = guessMimeFromURL(url);

    response = ResourceResponse(url, mime, static_cast<long long>(rawLen), charset);
    response.setHTTPStatusCode(rc);
    if (rawBody && rawLen > 0) {
        data.append(rawBody, rawLen);
    }
    std::free(rawBody);
}

void ResourceHandle::platformSetDefersLoading(bool)
{
}

void ResourceHandle::receivedCredential(const AuthenticationChallenge&, const Credential&)
{
}

void ResourceHandle::receivedRequestToContinueWithoutCredential(const AuthenticationChallenge&)
{
}

void ResourceHandle::receivedCancellation(const AuthenticationChallenge&)
{
}

void ResourceHandle::receivedRequestToPerformDefaultHandling(const AuthenticationChallenge&)
{
}

void ResourceHandle::receivedChallengeRejection(const AuthenticationChallenge&)
{
}

} // namespace WebCore

extern "C" int os9_webcore_network_poll(void)
{
    return os9_net_poll();
}
