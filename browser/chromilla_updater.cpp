/* Classic Mac OS 9 in-app GitHub Releases updater for Chromilla.
 * Zero WebKit dependencies — uses os9_net (Open Transport + Mbed TLS 3.6)
 * and Classic Mac OS File Manager to stream MacBinary II/III into both forks. */
#include "chromilla_updater.h"

#include <Multiverse.h>
#include <os9_net.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <strings.h>

namespace {

constexpr int kMaxRedirects = 6;
constexpr size_t kMaxJsonBytes = 96u * 1024u;
constexpr const char *kReleasesApiUrl =
    "https://api.github.com/repos/Destiouj/chromilla/releases?per_page=5";
constexpr unsigned char kTargetAppName[] = "\pChromilla New";

enum class UpdState {
    Idle,
    Checking,
    Downloading
};

static uint32_t readBE32(const uint8_t *p)
{
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

static bool parseHttpUrl(const std::string &url, std::string &scheme,
                         std::string &host, uint16_t &port, std::string &path)
{
    auto sp = url.find("://");
    if (sp == std::string::npos)
        return false;
    scheme = url.substr(0, sp);
    for (char &c : scheme)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (scheme != "http" && scheme != "https")
        return false;
    port = (scheme == "https") ? 443 : 80;

    size_t hostStart = sp + 3;
    size_t pathStart = url.find('/', hostStart);
    std::string hostPort = (pathStart == std::string::npos)
        ? url.substr(hostStart)
        : url.substr(hostStart, pathStart - hostStart);
    path = (pathStart == std::string::npos) ? "/" : url.substr(pathStart);

    auto colon = hostPort.rfind(':');
    if (colon != std::string::npos) {
        host = hostPort.substr(0, colon);
        int p = std::atoi(hostPort.substr(colon + 1).c_str());
        if (p > 0 && p < 65536)
            port = static_cast<uint16_t>(p);
    } else {
        host = hostPort;
    }
    return !host.empty();
}

static bool extractJsonString(const std::string &src, size_t from, size_t limit,
                              const char *key, std::string &out, size_t *outPos = nullptr)
{
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = src.find(needle, from);
    if (pos == std::string::npos || pos >= limit)
        return false;
    pos = src.find(':', pos + needle.size());
    if (pos == std::string::npos || pos >= limit)
        return false;
    ++pos;
    while (pos < limit && (src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\r' || src[pos] == '\n'))
        ++pos;
    if (pos >= limit || src[pos] != '"')
        return false;
    ++pos;
    std::string val;
    while (pos < limit && src[pos] != '"') {
        if (src[pos] == '\\' && pos + 1 < limit) {
            ++pos;
            char esc = src[pos];
            if (esc == 'n') val.push_back('\n');
            else if (esc == 'r') val.push_back('\r');
            else if (esc == 't') val.push_back('\t');
            else val.push_back(esc);
        } else {
            val.push_back(src[pos]);
        }
        ++pos;
    }
    out = val;
    if (outPos)
        *outPos = pos;
    return true;
}

static bool extractJsonUint(const std::string &src, size_t from, size_t limit,
                            const char *key, uint64_t &out)
{
    std::string needle = std::string("\"") + key + "\"";
    size_t pos = src.find(needle, from);
    if (pos == std::string::npos || pos >= limit)
        return false;
    pos = src.find(':', pos + needle.size());
    if (pos == std::string::npos || pos >= limit)
        return false;
    ++pos;
    while (pos < limit && (src[pos] == ' ' || src[pos] == '\t'))
        ++pos;
    if (pos >= limit || !std::isdigit(static_cast<unsigned char>(src[pos])))
        return false;
    out = std::strtoull(src.c_str() + pos, nullptr, 10);
    return true;
}

static bool parseReleaseInfo(const std::string &json, std::string &outTag,
                             std::string &outSha, std::string &outUrl,
                             uint64_t &outSize)
{
    size_t assetPos = json.find("\"Chromilla.bin\"");
    if (assetPos == std::string::npos)
        return false;

    /* Walk with brace depth (ignoring string literals) so nested "uploader":{...}
     * does not terminate the asset object before "size" and "browser_download_url". */
    size_t assetEnd = json.size();
    int depth = 1;
    bool inStr = false;
    for (size_t i = assetPos + 15; i < json.size(); ++i) {
        char ch = json[i];
        if (inStr) {
            if (ch == '\\' && i + 1 < json.size())
                ++i;
            else if (ch == '"')
                inStr = false;
        } else {
            if (ch == '"') {
                inStr = true;
            } else if (ch == '{') {
                ++depth;
            } else if (ch == '}') {
                if (--depth == 0) {
                    assetEnd = i;
                    break;
                }
            }
        }
    }
    extractJsonUint(json, assetPos, assetEnd, "size", outSize);
    if (!extractJsonString(json, assetPos, assetEnd, "browser_download_url", outUrl))
        return false;

    /* Walk back to grab tag_name and body ("from commit <sha>") of this release */
    size_t tagPos = json.rfind("\"tag_name\"", assetPos);
    if (tagPos != std::string::npos)
        extractJsonString(json, tagPos, assetPos, "tag_name", outTag);

    /* Walk forward to grab body ("from commit <sha>") of this release (GitHub emits body after assets) */
    size_t bodyPos = json.find("\"body\"", assetEnd);
    if (bodyPos != std::string::npos) {
        std::string body;
        if (extractJsonString(json, bodyPos, json.size(), "body", body)) {
            size_t fc = body.find("from commit ");
            if (fc != std::string::npos) {
                fc += 12;
                std::string sha;
                while (fc < body.size() && sha.size() < 7 &&
                       std::isxdigit(static_cast<unsigned char>(body[fc]))) {
                    sha.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(body[fc]))));
                    ++fc;
                }
                outSha = sha;
            }
        }
    }
    return true;
}

} // namespace

struct ChromillaUpdater {
    std::string currentSha;
    void *ctx { nullptr };
    ChromillaUpdaterStatusFn onStatus { nullptr };
    ChromillaUpdaterLogFn onLog { nullptr };

    UpdState state { UpdState::Idle };
    uint32_t netHandle { 0 };
    int statusCode { 0 };
    int redirects { 0 };
    std::string locationHeader;
    std::string currentUrl;

    /* API check JSON buffer */
    std::string jsonBuf;
    std::string targetTag;
    std::string targetSha;
    uint64_t expectedSize { 0 };

    /* MacBinary II/III streaming decoder state */
    uint8_t mbHdr[128];
    size_t mbHdrGot { 0 };
    bool mbOpen { false };
    bool mbError { false };
    std::string mbErrMsg;
    uint64_t mbDataLen { 0 };
    uint64_t mbDataPadded { 0 };
    uint64_t mbResLen { 0 };
    uint64_t streamPos { 0 };
    FSSpec outSpec { };
    short dfRef { 0 };
    short rfRef { 0 };
    unsigned long lastUiTicks { 0 };

    void log(const char *msg)
    {
        if (onLog && msg)
            onLog(ctx, msg);
    }

    void status(const char *msg, double progress, bool active)
    {
        if (onStatus && msg)
            onStatus(ctx, msg, progress, active ? 1 : 0);
    }

    void closeOutput(bool deletePartial)
    {
        if (dfRef) {
            FSClose(dfRef);
            dfRef = 0;
        }
        if (rfRef) {
            FSClose(rfRef);
            rfRef = 0;
        }
        if (mbOpen && deletePartial) {
            FSpDelete(&outSpec);
        } else if (mbOpen) {
            FlushVol(nullptr, outSpec.vRefNum);
        }
        mbOpen = false;
    }

    void resetDecoder()
    {
        closeOutput(true);
        mbHdrGot = 0;
        mbError = false;
        mbErrMsg.clear();
        mbDataLen = 0;
        mbDataPadded = 0;
        mbResLen = 0;
        streamPos = 0;
    }

    void failAndStop(const char *msg)
    {
        resetDecoder();
        state = UpdState::Idle;
        log(msg);
        status(msg, 0.0, false);
    }

    bool openMacBinaryOutput()
    {
        if (mbHdr[0] != 0 || mbHdr[1] < 1 || mbHdr[1] > 63) {
            mbError = true;
            mbErrMsg = "Update failed: invalid MacBinary header";
            return false;
        }
        OSType ftype = static_cast<OSType>(readBE32(mbHdr + 65));
        OSType fcreator = static_cast<OSType>(readBE32(mbHdr + 69));
        mbDataLen = readBE32(mbHdr + 83);
        mbResLen = readBE32(mbHdr + 87);
        mbDataPadded = (mbDataLen + 127ULL) & ~127ULL;

        OSErr err = FSMakeFSSpec(0, 0, kTargetAppName, &outSpec);
        if (err == noErr) {
            FSpDelete(&outSpec);
        } else if (err != fnfErr) {
            mbError = true;
            mbErrMsg = "Update failed: FSMakeFSSpec error";
            return false;
        }

        err = FSpCreate(&outSpec, fcreator ? fcreator : 'CHRM',
                        ftype ? ftype : 'APPL', smSystemScript);
        if (err != noErr) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "Update failed: FSpCreate err=%d", static_cast<int>(err));
            mbError = true;
            mbErrMsg = buf;
            return false;
        }
        mbOpen = true;

        err = FSpOpenDF(&outSpec, fsWrPerm, &dfRef);
        if (err != noErr) {
            dfRef = 0;
            mbError = true;
            mbErrMsg = "Update failed: FSpOpenDF error";
            return false;
        }
        if (mbResLen > 0) {
            err = FSpOpenRF(&outSpec, fsWrPerm, &rfRef);
            if (err != noErr) {
                rfRef = 0;
                mbError = true;
                mbErrMsg = "Update failed: FSpOpenRF error";
                return false;
            }
        }
        char buf[160];
        std::snprintf(buf, sizeof(buf), "UPDATE: Decoding MacBinary -> Chromilla New (data=%lu res=%lu)",
                      static_cast<unsigned long>(mbDataLen), static_cast<unsigned long>(mbResLen));
        log(buf);
        return true;
    }

    void writeChunkToForks(const uint8_t *data, size_t len)
    {
        if (mbError || len == 0)
            return;

        size_t off = 0;
        while (off < len && !mbError) {
            if (mbHdrGot < 128) {
                size_t take = std::min<size_t>(128 - mbHdrGot, len - off);
                std::memcpy(mbHdr + mbHdrGot, data + off, take);
                mbHdrGot += take;
                off += take;
                streamPos += take;
                if (mbHdrGot == 128) {
                    if (!openMacBinaryOutput())
                        return;
                }
                continue;
            }

            uint64_t bodyOff = streamPos - 128ULL;
            if (bodyOff < mbDataLen) {
                uint64_t rem = mbDataLen - bodyOff;
                size_t take = static_cast<size_t>(std::min<uint64_t>(rem, len - off));
                long count = static_cast<long>(take);
                OSErr err = FSWrite(dfRef, &count, data + off);
                if (err != noErr) {
                    mbError = true;
                    mbErrMsg = "Update failed: disk write error (data fork)";
                    return;
                }
                off += take;
                streamPos += take;
            } else if (bodyOff < mbDataPadded) {
                uint64_t rem = mbDataPadded - bodyOff;
                size_t take = static_cast<size_t>(std::min<uint64_t>(rem, len - off));
                off += take;
                streamPos += take;
            } else if (bodyOff < mbDataPadded + mbResLen) {
                uint64_t rem = (mbDataPadded + mbResLen) - bodyOff;
                size_t take = static_cast<size_t>(std::min<uint64_t>(rem, len - off));
                long count = static_cast<long>(take);
                OSErr err = FSWrite(rfRef, &count, data + off);
                if (err != noErr) {
                    mbError = true;
                    mbErrMsg = "Update failed: disk write error (resource fork)";
                    return;
                }
                off += take;
                streamPos += take;
            } else {
                /* Trailing MacBinary padding bytes */
                streamPos += (len - off);
                break;
            }
        }

        unsigned long now = static_cast<unsigned long>(TickCount());
        if ((now - lastUiTicks) >= 20u) {
            lastUiTicks = now;
            double total = expectedSize > 0
                ? static_cast<double>(expectedSize)
                : static_cast<double>(128ULL + mbDataPadded + mbResLen);
            double pct = (total > 0.0) ? std::clamp(streamPos / total, 0.0, 1.0) : 0.0;
            char msg[128];
            std::snprintf(msg, sizeof(msg), "Updating: %.1f / %.1f MB (%.0f%%)",
                          streamPos / (1024.0 * 1024.0),
                          total / (1024.0 * 1024.0),
                          pct * 100.0);
            status(msg, pct, true);
        }
    }

    bool startRequest(const std::string &url, bool isApi);
};

namespace {

static void updOnResp(void *vctx, int code, const char *, const Os9NetHeader *hdrs, size_t n)
{
    auto *u = static_cast<ChromillaUpdater *>(vctx);
    u->statusCode = code;
    u->locationHeader.clear();
    for (size_t i = 0; i < n; ++i) {
        if (!hdrs[i].name || !hdrs[i].value)
            continue;
        if (strcasecmp(hdrs[i].name, "Location") == 0) {
            u->locationHeader = hdrs[i].value;
        } else if (u->state == UpdState::Downloading &&
                   u->expectedSize == 0 &&
                   strcasecmp(hdrs[i].name, "Content-Length") == 0) {
            u->expectedSize = std::strtoull(hdrs[i].value, nullptr, 10);
        }
    }
    if ((code == 301 || code == 302 || code == 303 || code == 307 || code == 308) &&
        !u->locationHeader.empty() && u->redirects < kMaxRedirects) {
        std::string nextUrl = u->locationHeader;
        bool isApi = (u->state == UpdState::Checking);
        uint32_t old = u->netHandle;
        u->netHandle = 0;
        if (old)
            os9_net_cancel(old);
        u->redirects++;
        u->startRequest(nextUrl, isApi);
    }
}

static void updOnData(void *vctx, const uint8_t *data, size_t len)
{
    auto *u = static_cast<ChromillaUpdater *>(vctx);
    if (!data || len == 0)
        return;
    if (u->state == UpdState::Checking) {
        if (u->jsonBuf.size() < kMaxJsonBytes) {
            size_t room = kMaxJsonBytes - u->jsonBuf.size();
            u->jsonBuf.append(reinterpret_cast<const char *>(data), std::min(len, room));
        }
    } else if (u->state == UpdState::Downloading) {
        u->writeChunkToForks(data, len);
    }
}

static void updOnFinish(void *vctx)
{
    auto *u = static_cast<ChromillaUpdater *>(vctx);
    u->netHandle = 0;

    if (u->state == UpdState::Checking) {
        if (u->statusCode != 200) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "Update check failed (HTTP %d)", u->statusCode);
            u->failAndStop(buf);
            return;
        }
        std::string dlUrl;
        uint64_t sz = 0;
        if (!parseReleaseInfo(u->jsonBuf, u->targetTag, u->targetSha, dlUrl, sz)) {
            u->failAndStop("Update check failed: no Chromilla.bin release asset found");
            return;
        }
        u->jsonBuf.clear();

        if (!u->currentSha.empty() && u->currentSha != "unknown" &&
            !u->targetSha.empty() && u->targetSha == u->currentSha) {
            char buf[128];
            std::snprintf(buf, sizeof(buf), "Up to date (%s / %s)",
                          u->targetTag.c_str(), u->currentSha.c_str());
            u->state = UpdState::Idle;
            u->log(buf);
            u->status(buf, 1.0, false);
            return;
        }

        char msg[160];
        std::snprintf(msg, sizeof(msg), "UPDATE: Found %s (%s vs %s) -> downloading...",
                      u->targetTag.c_str(),
                      u->targetSha.empty() ? "new" : u->targetSha.c_str(),
                      u->currentSha.c_str());
        u->log(msg);
        u->expectedSize = sz;
        u->redirects = 0;
        u->resetDecoder();
        u->state = UpdState::Downloading;
        u->status("Downloading Chromilla update...", 0.02, true);
        if (!u->startRequest(dlUrl, false))
            u->failAndStop("Update download failed to start");
        return;
    }

    if (u->state == UpdState::Downloading) {
        if (u->statusCode != 200) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "Update download failed (HTTP %d)", u->statusCode);
            u->failAndStop(buf);
            return;
        }
        if (u->mbError) {
            std::string em = u->mbErrMsg;
            u->failAndStop(em.c_str());
            return;
        }
        if (!u->mbOpen || u->streamPos < 128ULL + u->mbDataPadded + u->mbResLen) {
            u->failAndStop("Update download incomplete");
            return;
        }
        u->closeOutput(false);
        u->state = UpdState::Idle;
        char done[160];
        std::snprintf(done, sizeof(done),
                      "Updated! Quit & run 'Chromilla New' (%s %s)",
                      u->targetTag.c_str(),
                      u->targetSha.c_str());
        u->log(done);
        u->status(done, 1.0, false);
    }
}

static void updOnError(void *vctx, int err, const char *msg)
{
    auto *u = static_cast<ChromillaUpdater *>(vctx);
    u->netHandle = 0;
    char buf[160];
    std::snprintf(buf, sizeof(buf), "Update failed (%d): %s", err, msg ? msg : "Network error");
    u->failAndStop(buf);
}

} // namespace

bool ChromillaUpdater::startRequest(const std::string &url, bool isApi)
{
    std::string scheme, host, path;
    uint16_t port = 0;
    if (!parseHttpUrl(url, scheme, host, port, path))
        return false;
    currentUrl = url;

    static const Os9NetHeader kApiHdrs[] = {
        { "Accept", "application/vnd.github+json" },
        { "User-Agent", "Chromilla-OS9-Updater/0.6" }
    };
    static const Os9NetHeader kDlHdrs[] = {
        { "User-Agent", "Chromilla-OS9-Updater/0.6" }
    };

    Os9NetRequest req;
    std::memset(&req, 0, sizeof(req));
    req.method = "GET";
    req.scheme = scheme.c_str();
    req.host = host.c_str();
    req.port = port;
    req.path = path.c_str();
    req.headers = isApi ? kApiHdrs : kDlHdrs;
    req.header_count = isApi ? 2 : 1;
    req.timeout_ms = 60000;

    Os9NetCallbacks cb = { this, updOnResp, updOnData, updOnFinish, updOnError };
    netHandle = os9_net_start(&req, &cb);
    return netHandle != 0;
}

extern "C" {

ChromillaUpdater *chromilla_updater_create(
    const char *current_sha,
    void *ctx,
    ChromillaUpdaterStatusFn on_status,
    ChromillaUpdaterLogFn on_log)
{
    auto *u = new ChromillaUpdater();
    if (current_sha && current_sha[0]) {
        for (size_t i = 0; current_sha[i] && i < 7; ++i)
            u->currentSha.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(current_sha[i]))));
    } else {
        u->currentSha = "unknown";
    }
    u->ctx = ctx;
    u->onStatus = on_status;
    u->onLog = on_log;
    return u;
}

void chromilla_updater_destroy(ChromillaUpdater *u)
{
    if (!u)
        return;
    chromilla_updater_cancel(u);
    delete u;
}

void chromilla_updater_check(ChromillaUpdater *u)
{
    if (!u || u->state != UpdState::Idle)
        return;
    u->jsonBuf.clear();
    u->targetTag.clear();
    u->targetSha.clear();
    u->expectedSize = 0;
    u->redirects = 0;
    u->resetDecoder();
    u->state = UpdState::Checking;
    u->log("UPDATE: Checking GitHub Releases...");
    u->status("Checking for updates...", 0.05, true);
    if (!u->startRequest(kReleasesApiUrl, true))
        u->failAndStop("Update check failed to start");
}

void chromilla_updater_cancel(ChromillaUpdater *u)
{
    if (!u)
        return;
    if (u->netHandle) {
        uint32_t h = u->netHandle;
        u->netHandle = 0;
        os9_net_cancel(h);
    }
    u->resetDecoder();
    u->state = UpdState::Idle;
}

int chromilla_updater_is_active(const ChromillaUpdater *u)
{
    return (u && u->state != UpdState::Idle) ? 1 : 0;
}

} // extern "C"
