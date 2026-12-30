#pragma once

#include "CertificateSummary.h"
#include <optional>
#include <wtf/Vector.h>

namespace WebCore {

class ResourceError;
class ResourceResponse;

class CertificateInfo {
public:
    CertificateInfo() = default;
    explicit CertificateInfo(const ResourceResponse&) { }
    explicit CertificateInfo(const ResourceError&) { }
    ~CertificateInfo() = default;

    CertificateInfo isolatedCopy() const { return *this; }

    bool containsNonRootSHA1SignedCertificate() const { return false; }
    std::optional<CertificateSummary> summary() const { return std::nullopt; }
    bool isEmpty() const { return m_certificateChain.isEmpty(); }

    const Vector<Vector<uint8_t>>& certificateChain() const { return m_certificateChain; }
    void setCertificateChain(Vector<Vector<uint8_t>>&& chain) { m_certificateChain = WTFMove(chain); }

    bool operator==(const CertificateInfo& other) const
    {
        return m_certificateChain == other.m_certificateChain;
    }

private:
    Vector<Vector<uint8_t>> m_certificateChain;
};

} // namespace WebCore
