/* Classic Mac OS 9 PAL implementations:
 *  - PAL::CryptoDigest backed by Mbed TLS 3.6 (mbedtls_md)
 *  - PAL::gunzip backed by zlib 1.3.1 (inflateInit2 with gzip wrapper)
 */
#include "config.h"
#include "CryptoDigest.h"
#include "Gunzip.h"

#include <mbedtls/md.h>
#include <zlib.h>

#include <wtf/HexNumber.h>
#include <wtf/text/StringBuilder.h>

namespace PAL {

struct CryptoDigestContext {
    WTF_MAKE_STRUCT_FAST_ALLOCATED;

    mbedtls_md_context_t ctx;
    const mbedtls_md_info_t* info { nullptr };
    bool initialized { false };

    explicit CryptoDigestContext(mbedtls_md_type_t type)
    {
        mbedtls_md_init(&ctx);
        info = mbedtls_md_info_from_type(type);
        if (info && mbedtls_md_setup(&ctx, info, 0) == 0 && mbedtls_md_starts(&ctx) == 0)
            initialized = true;
    }

    ~CryptoDigestContext()
    {
        mbedtls_md_free(&ctx);
    }
};

CryptoDigest::CryptoDigest() = default;
CryptoDigest::~CryptoDigest() = default;

std::unique_ptr<CryptoDigest> CryptoDigest::create(CryptoDigest::Algorithm algorithm)
{
    mbedtls_md_type_t mdType = MBEDTLS_MD_NONE;
    switch (algorithm) {
    case Algorithm::SHA_1:
        mdType = MBEDTLS_MD_SHA1;
        break;
    case Algorithm::SHA_224:
        mdType = MBEDTLS_MD_SHA224;
        break;
    case Algorithm::SHA_256:
        mdType = MBEDTLS_MD_SHA256;
        break;
    case Algorithm::SHA_384:
        mdType = MBEDTLS_MD_SHA384;
        break;
    case Algorithm::SHA_512:
        mdType = MBEDTLS_MD_SHA512;
        break;
    }
    auto context = makeUnique<CryptoDigestContext>(mdType);
    if (!context->initialized)
        return nullptr;

    std::unique_ptr<CryptoDigest> digest(new CryptoDigest);
    digest->m_context = WTFMove(context);
    return digest;
}

void CryptoDigest::addBytes(const void* input, size_t length)
{
    if (!m_context || !m_context->initialized || !input || !length)
        return;
    mbedtls_md_update(&m_context->ctx, static_cast<const unsigned char*>(input), length);
}

Vector<uint8_t> CryptoDigest::computeHash()
{
    if (!m_context || !m_context->initialized || !m_context->info)
        return { };
    size_t digestLen = mbedtls_md_get_size(m_context->info);
    Vector<uint8_t> result(digestLen);
    if (mbedtls_md_finish(&m_context->ctx, result.data()) != 0)
        return { };
    return result;
}

String CryptoDigest::toHexString()
{
    auto hash = computeHash();
    StringBuilder builder;
    builder.reserveCapacity(hash.size() * 2);
    for (uint8_t byte : hash)
        builder.append(hex(byte, 2, Lowercase));
    return builder.toString();
}

Vector<LChar> gunzip(const unsigned char* data, size_t length)
{
    if (!data || !length)
        return { };

    z_stream zs { };
    zs.next_in = const_cast<Bytef*>(data);
    zs.avail_in = static_cast<uInt>(length);

    if (inflateInit2(&zs, 16 + MAX_WBITS) != Z_OK)
        return { };

    Vector<LChar> output;
    unsigned char chunk[16384];
    int rc = Z_OK;
    while (rc == Z_OK) {
        zs.next_out = chunk;
        zs.avail_out = sizeof(chunk);
        rc = inflate(&zs, Z_NO_FLUSH);
        size_t produced = sizeof(chunk) - zs.avail_out;
        if (produced)
            output.append(chunk, produced);
    }

    inflateEnd(&zs);
    if (rc != Z_STREAM_END)
        return { };
    return output;
}

} // namespace PAL
