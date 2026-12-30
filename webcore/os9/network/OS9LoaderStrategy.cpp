/* Shared WebCore PlatformStrategies & real LoaderStrategy for Classic Mac OS 9. */
#include "config.h"
#include "OS9LoaderStrategy.h"

#include "BlobDataFileReference.h"
#include "BlobPart.h"
#include "BlobRegistry.h"
#include "BlobRegistryImpl.h"
#include "CachedResource.h"
#include "FrameLoader.h"
#include "LoaderStrategy.h"
#include "LocalFrame.h"
#include "MediaStrategy.h"
#include "PlatformStrategies.h"
#include "PolicyContainer.h"
#include "ResourceError.h"
#include "ResourceHandle.h"
#include "ResourceRequest.h"
#include "ResourceResponse.h"
#include "SecurityOriginData.h"
#include "SubresourceLoader.h"

#include <wtf/CompletionHandler.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/URL.h>

namespace WebCore {

namespace {

class OS9LoaderStrategy final : public LoaderStrategy {
public:
    void loadResource(LocalFrame& frame, CachedResource& resource, ResourceRequest&& request, const ResourceLoaderOptions& options, CompletionHandler<void(RefPtr<SubresourceLoader>&&)>&& completionHandler) final
    {
        SubresourceLoader::create(frame, resource, WTFMove(request), options,
            [completionHandler = WTFMove(completionHandler)](RefPtr<SubresourceLoader>&& loader) mutable {
                RefPtr<SubresourceLoader> toStart = loader;
                completionHandler(WTFMove(loader));
                if (toStart && !toStart->reachedTerminalState())
                    toStart->start();
            });
    }

    void loadResourceSynchronously(FrameLoader& frameLoader, ResourceLoaderIdentifier, const ResourceRequest& request, ClientCredentialPolicy, const FetchOptions&, const HTTPHeaderMap&, ResourceError& error, ResourceResponse& response, Vector<uint8_t>& data) final
    {
        ResourceHandle::platformLoadResourceSynchronously(
            frameLoader.networkingContext(),
            request,
            StoredCredentialsPolicy::Use,
            nullptr,
            error,
            response,
            data);
    }

    void pageLoadCompleted(Page&) final { }
    void browsingContextRemoved(LocalFrame&) final { }
    void remove(ResourceLoader*) final { }
    void setDefersLoading(ResourceLoader&, bool) final { }
    void crossOriginRedirectReceived(ResourceLoader*, const URL&) final { }
    void servePendingRequests(ResourceLoadPriority) final { }
    void suspendPendingRequests() final { }
    void resumePendingRequests() final { }

    void startPingLoad(LocalFrame&, ResourceRequest&, const HTTPHeaderMap&, const FetchOptions&, ContentSecurityPolicyImposition, PingLoadCompletionHandler&& completionHandler) final
    {
        if (completionHandler)
            completionHandler({ }, { });
    }

    void preconnectTo(FrameLoader&, const URL&, StoredCredentialsPolicy, ShouldPreconnectAsFirstParty, PreconnectCompletionHandler&& completionHandler) final
    {
        if (completionHandler)
            completionHandler({ });
    }

    void setCaptureExtraNetworkLoadMetricsEnabled(bool) final { }
    bool isOnLine() const final { return true; }
    void addOnlineStateChangeListener(Function<void(bool)>&&) final { }

    void isResourceLoadFinished(CachedResource& resource, CompletionHandler<void(bool)>&& callback) final
    {
        callback(!resource.isLoading());
    }
};

class OS9MediaStrategy final : public MediaStrategy {
public:
    OS9MediaStrategy() = default;
    ~OS9MediaStrategy() final = default;
};

class OS9BlobRegistry final : public BlobRegistry {
public:
    void registerInternalFileBlobURL(const URL& url, Ref<BlobDataFileReference>&& ref, const String&, const String& contentType) final
    {
        m_impl.registerInternalFileBlobURL(url, WTFMove(ref), contentType);
    }
    void registerInternalBlobURL(const URL& url, Vector<BlobPart>&& parts, const String& contentType) final
    {
        m_impl.registerInternalBlobURL(url, WTFMove(parts), contentType);
    }
    void registerBlobURL(const URL& url, const URL& srcURL, const PolicyContainer& policy, const std::optional<SecurityOriginData>& topOrigin) final
    {
        m_impl.registerBlobURL(url, srcURL, policy, topOrigin);
    }
    void registerInternalBlobURLOptionallyFileBacked(const URL& url, const URL& srcURL, RefPtr<BlobDataFileReference>&& ref, const String& contentType) final
    {
        m_impl.registerInternalBlobURLOptionallyFileBacked(url, srcURL, WTFMove(ref), contentType, { });
    }
    void registerInternalBlobURLForSlice(const URL& url, const URL& srcURL, long long start, long long end, const String& contentType) final
    {
        m_impl.registerInternalBlobURLForSlice(url, srcURL, start, end, contentType);
    }
    void unregisterBlobURL(const URL& url, const std::optional<SecurityOriginData>& topOrigin) final
    {
        m_impl.unregisterBlobURL(url, topOrigin);
    }
    void registerBlobURLHandle(const URL& url, const std::optional<SecurityOriginData>& topOrigin) final
    {
        m_impl.registerBlobURLHandle(url, topOrigin);
    }
    void unregisterBlobURLHandle(const URL& url, const std::optional<SecurityOriginData>& topOrigin) final
    {
        m_impl.unregisterBlobURLHandle(url, topOrigin);
    }
    unsigned long long blobSize(const URL& url) final
    {
        return m_impl.blobSize(url);
    }
    void writeBlobsToTemporaryFilesForIndexedDB(const Vector<String>&, CompletionHandler<void(Vector<String>&&)>&& completionHandler) final
    {
        completionHandler({ });
    }
    BlobRegistryImpl* blobRegistryImpl() final { return &m_impl; }

private:
    BlobRegistryImpl m_impl;
};

class OS9PlatformStrategies final : public PlatformStrategies {
    friend class NeverDestroyed<OS9PlatformStrategies>;
public:
    static OS9PlatformStrategies& singleton()
    {
        static NeverDestroyed<OS9PlatformStrategies> instance;
        return instance.get();
    }

private:
    LoaderStrategy* createLoaderStrategy() final { return &m_loaderStrategy; }
    PasteboardStrategy* createPasteboardStrategy() final { return nullptr; }
    MediaStrategy* createMediaStrategy() final { return &m_mediaStrategy; }
    BlobRegistry* createBlobRegistry() final { return &m_blobRegistry; }

    OS9LoaderStrategy m_loaderStrategy;
    OS9MediaStrategy m_mediaStrategy;
    OS9BlobRegistry m_blobRegistry;
};

} // namespace

void initializeOS9PlatformStrategies()
{
    static bool initialized = false;
    if (initialized)
        return;
    initialized = true;
    setPlatformStrategies(&OS9PlatformStrategies::singleton());
}

} // namespace WebCore
