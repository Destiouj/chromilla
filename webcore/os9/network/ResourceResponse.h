#pragma once

#include "CertificateInfo.h"
#include "ResourceResponseBase.h"

namespace WebCore {

class ResourceResponse : public ResourceResponseBase {
public:
    ResourceResponse() = default;

    ResourceResponse(const URL& url, const String& mimeType, long long expectedLength, const String& textEncodingName)
        : ResourceResponseBase(url, mimeType, expectedLength, textEncodingName)
    {
    }

    ResourceResponse(ResourceResponseBase&& base)
        : ResourceResponseBase(WTFMove(base))
    {
    }

private:
    friend class ResourceResponseBase;

    void doUpdateResourceResponse() { }
    String platformSuggestedFilename() const { return emptyString(); }
    CertificateInfo platformCertificateInfo(std::span<const std::byte>) const { return { }; }
};

} // namespace WebCore
