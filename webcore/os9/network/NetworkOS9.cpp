/* Classic Mac OS 9 WebCore networking shims (Stage 3B). */
#include "config.h"

#include "DNSResolveQueue.h"
#include "NetworkStateNotifier.h"
#include "ResourceHandle.h"
#include "ResourceHandleClient.h"
#include "ResourceHandleInternal.h"
#include "ResourceRequest.h"
#include "ResourceResponse.h"
#include "ResourceError.h"
#include "SharedBuffer.h"
#include <cstdio>

namespace WebCore {

void NetworkStateNotifier::updateStateWithoutNotifying()
{
    m_isOnLine = true;
}

void NetworkStateNotifier::startObserving()
{
    m_isOnLine = true;
}

ResourceHandleInternal::~ResourceHandleInternal() = default;

ResourceHandle::~ResourceHandle() = default;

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

            ResourceResponse response(url, "application/octet-stream"_s, static_cast<long long>(data.size()), emptyString());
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
    }

    scheduleFailure(BlockedFailure);
    return true;
}

void ResourceHandle::cancel()
{
    if (d->m_client)
        d->m_client = nullptr;
}

void ResourceHandle::platformLoadResourceSynchronously(NetworkingContext*, const ResourceRequest& request, StoredCredentialsPolicy, SecurityOrigin*, ResourceError& error, ResourceResponse&, Vector<uint8_t>&)
{
    error = ResourceError("OS9Network"_s, -1, request.url(), "Synchronous network load not implemented yet"_s);
}

void ResourceHandle::platformSetDefersLoading(bool)
{
}

void ResourceHandle::platformContinueSynchronousDidReceiveResponse()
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

bool ResourceHandle::loadsBlocked()
{
    return false;
}

} // namespace WebCore
