#pragma once

#include "CertificateInfo.h"
#include "ResourceErrorBase.h"

namespace WebCore {

class ResourceError : public ResourceErrorBase {
public:
    ResourceError(Type type = Type::Null)
        : ResourceErrorBase(type)
    {
    }

    ResourceError(const String& domain, int errorCode, const URL& failingURL, const String& localizedDescription, Type type = Type::General, IsSanitized isSanitized = IsSanitized::No)
        : ResourceErrorBase(domain, errorCode, failingURL, localizedDescription, type, isSanitized)
    {
    }

    static ResourceError timeoutError(const URL& failingURL)
    {
        return ResourceError("OS9Network"_s, -1, failingURL, "Request timed out"_s, Type::Timeout);
    }

    ErrorRecoveryMethod errorRecoveryMethod() const { return ErrorRecoveryMethod::NoRecovery; }

    static bool platformCompare(const ResourceError&, const ResourceError&) { return true; }

private:
    friend class ResourceErrorBase;
    void doPlatformIsolatedCopy(const ResourceError&) { }
};

} // namespace WebCore
