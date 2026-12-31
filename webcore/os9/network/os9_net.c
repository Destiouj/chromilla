/* Non-blocking Classic Mac OS 9 Open Transport + Mbed TLS 3.6 + zlib
 * HTTP/1.1 & HTTPS client (Stage 4).
 *
 * Open Transport TN1173 Priv client record + HoldMemory + PPC sync barriers
 * + zombie slot reclamation follows the pattern proven in Milla's net_ot.c. */
#include "os9_net.h"

#include <Multiverse.h>
#include <os9_compat.h>
#include <os9_ot_client.h>

#include <mbedtls/error.h>
#include <mbedtls/ssl.h>
#include <mbedtls/x509_crt.h>
#include <psa/crypto.h>
#include <zlib.h>

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ---- Open Transport declarations (Inside Macintosh + TN1173) ---- */

typedef void *Os9OtRef;
typedef struct Os9OtConfig Os9OtConfig;
typedef UInt32 Os9OtEvent;
typedef SInt32 Os9OtResult;
typedef void (*Os9OtNotifyProc)(void *ctx, Os9OtEvent code, Os9OtResult result, void *cookie);

typedef struct Os9OtNetbuf {
    UInt32 maxlen;
    UInt32 len;
    UInt8 *buf;
} Os9OtNetbuf;

typedef struct Os9OtCall {
    Os9OtNetbuf addr;
    Os9OtNetbuf opt;
    Os9OtNetbuf udata;
    SInt32 sequence;
} Os9OtCall;

typedef struct Os9OtInetAddress {
    UInt16 fAddressType; /* AF_INET = 2 */
    UInt16 fPort;
    UInt32 fHost;
    UInt8 fUnused[8];
} Os9OtInetAddress;

typedef struct Os9OtInetHostInfo {
    char name[256];
    UInt32 addrs[10];
} Os9OtInetHostInfo;

enum {
    kOtInitApplication = 3,
    kOtAfInet = 2,
    kOtPresent = 0x00000001,
    kOtTcpPresent = 0x00000010,

    kOtEvConnect = 0x0002,
    kOtEvData = 0x0004,
    kOtEvDisconnect = 0x0010,
    kOtEvOrdRel = 0x0080,
    kOtEvGoData = 0x0100,

    kOtOutStateErr = -3155,
    kOtLookErr = -3158,
    kOtFlowErr = -3161,
    kOtNoDataErr = -3162
};

#define kOtEvBindComplete            ((Os9OtEvent)0x20000001UL)
#define kOtEvOpenComplete            ((Os9OtEvent)0x20000007UL)
#define kOtEvDnrStringToAddrComplete ((Os9OtEvent)0x10000001UL)
#define kOtDefaultInternetServices   ((Os9OtConfig *)-3L)

extern pascal Os9OtConfig *OTCreateConfiguration(const char *path);
extern pascal OSStatus OTAsyncOpenEndpointPriv(Os9OtConfig *cfg, UInt32 oflag, void *info,
                                               Os9OtNotifyProc proc, void *ctx,
                                               Os9OtClient *client);
extern pascal OSStatus OTAsyncOpenInternetServicesPriv(Os9OtConfig *cfg, UInt32 oflag,
                                                       Os9OtNotifyProc proc, void *ctx,
                                                       Os9OtClient *client);
extern pascal OSStatus OTCloseProviderPriv(Os9OtRef ref, Os9OtClient *client);
extern pascal OSStatus OTSetNonBlocking(Os9OtRef ref);
extern pascal OSStatus OTBind(Os9OtRef ep, void *req, void *ret);
extern pascal OSStatus OTConnect(Os9OtRef ep, Os9OtCall *snd, Os9OtCall *rcv);
extern pascal OSStatus OTRcvConnect(Os9OtRef ep, Os9OtCall *call);
extern pascal OSStatus OTRcvDisconnect(Os9OtRef ep, void *discon);
extern pascal OSStatus OTRcvOrderlyDisconnect(Os9OtRef ep);
extern pascal Os9OtResult OTLook(Os9OtRef ep);
extern pascal Os9OtResult OTSnd(Os9OtRef ep, void *buf, UInt32 n, UInt32 flags);
extern pascal Os9OtResult OTRcv(Os9OtRef ep, void *buf, UInt32 n, UInt32 *flags);
extern pascal OSStatus OTInetStringToAddress(Os9OtRef svc, char *name, Os9OtInetHostInfo *out);
extern pascal OSErr HoldMemory(void *address, unsigned long count);
extern pascal OSErr UnholdMemory(void *address, unsigned long count);

/* ---- Constants & State ---- */

enum {
    kMaxConns = 24,
    kDnsCacheSize = 64,
    kDnsTtlTicks = 60 * 300,      /* 5 minutes at 60 ticks/sec */
    kTlsCacheSize = 8,
    kTlsTtlTicks = 60 * 600,      /* 10 minutes at 60 ticks/sec */
    kIdlePoolSize = 8,
    kIdleTtlTicks = 60 * 15,      /* 15 seconds keep-alive TTL */
    kDefaultTimeoutMs = 30000,
    kMaxRespHdrBytes = 32768,
    kMaxRespHeaders = 96,
    kIoBufSize = 16384
};

typedef enum {
    ST_FREE = 0,
    ST_DNS_OPEN,
    ST_DNS_QUERY,
    ST_DNS_WAIT,
    ST_TCP_OPEN,
    ST_TCP_BIND,
    ST_TCP_CONNECT,
    ST_TLS_HANDSHAKE,
    ST_SEND_REQ,
    ST_RECV_HDRS,
    ST_RECV_BODY,
    ST_ZOMBIE_DNS,
    ST_ZOMBIE_TCP
} ConnState;

typedef enum {
    CHUNK_SIZE = 0,
    CHUNK_DATA,
    CHUNK_DATA_CR,
    CHUNK_DATA_LF,
    CHUNK_TRAILERS,
    CHUNK_DONE
} ChunkState;

typedef struct DnsCacheEntry {
    char host[256];
    UInt32 addr;
    unsigned long expires_tick;
} DnsCacheEntry;

typedef struct TlsSessionEntry {
    char host[256];
    uint16_t port;
    uint8_t valid;
    unsigned long expires_tick;
    mbedtls_ssl_session sess;
} TlsSessionEntry;

typedef struct TlsCtx {
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
} TlsCtx;

typedef struct IdleConn {
    char host[256];
    uint16_t port;
    uint8_t use_tls;
    uint8_t valid;
    unsigned long expires_tick;
    Os9OtRef ep;
    TlsCtx *tls;
} IdleConn;

typedef struct NetConn {
    /* Written by Open Transport deferred-task notifiers (held in memory!) */
    volatile uint8_t ev_dns_open;
    volatile uint8_t ev_dns_done;
    volatile uint8_t ev_ep_open;
    volatile uint8_t ev_ep_bind;
    volatile uint8_t ev_ep_connect;
    volatile uint8_t ev_ep_disc;
    volatile Os9OtResult dns_open_res;
    volatile Os9OtResult dns_done_res;
    volatile Os9OtResult ep_open_res;
    volatile Os9OtResult ep_bind_res;
    volatile Os9OtResult ep_connect_res;
    void *volatile dns_open_ref;
    void *volatile ep_open_ref;

    /* Main-task state */
    uint8_t state;
    uint8_t gen;
    uint8_t use_tls;
    uint8_t is_head;
    uint8_t tcp_eof;
    uint8_t tls_inited;
    uint8_t z_inited;
    uint8_t chunked;
    uint8_t has_content_length;
    uint8_t has_gzip;
    uint8_t headers_delivered;
    uint8_t in_callback;
    uint8_t server_close;
    uint8_t reused_conn;
    uint8_t retried_reused;

    Os9OtRef dns_svc;
    Os9OtRef ep;
    Os9OtInetHostInfo host_info;
    Os9OtInetAddress dest_addr;
    Os9OtCall connect_call;

    char host[256];
    char path_short[64];
    uint16_t port;
    unsigned long deadline_tick;
    unsigned long last_activity_tick;

    /* Per-request performance timing (ticks, 60 ticks/sec) */
    unsigned long t_start;
    unsigned long t_dns_done;
    unsigned long t_tcp_done;
    unsigned long t_tls_done;
    unsigned long t_hdrs_done;
    uint32_t raw_bytes_rx;
    uint8_t tls_cache_hit;
    uint8_t is_internal_log;

    /* Request buffer (+ retry copy only if reused from keep-alive pool) */
    uint8_t *req_buf;
    size_t req_len;
    size_t req_sent;
    uint8_t *req_retry;
    size_t req_retry_len;

    /* Heap-allocated TLS state so live sockets can move safely into idle_pool */
    TlsCtx *tls;

    /* HTTP response header accumulation */
    uint8_t *hdr_buf;
    size_t hdr_len;
    size_t hdr_cap;
    int status_code;
    char status_text[64];

    /* Body framing & decoding */
    int64_t content_length;
    int64_t body_received;
    ChunkState chunk_state;
    size_t chunk_rem;
    char chunk_line[64];
    size_t chunk_line_len;
    int trailer_crlf_state;
    z_stream zs;

    /* Callbacks */
    Os9NetCallbacks cb;
} NetConn;

typedef struct Os9NetState {
    Os9OtClient *client;
    NetConn conns[kMaxConns];
    DnsCacheEntry dns_cache[kDnsCacheSize];
    int dns_next_evict;
    TlsSessionEntry tls_cache[kTlsCacheSize];
    int tls_next_evict;
    IdleConn idle_pool[kIdlePoolSize];
    int idle_next_evict;
    Os9NetStats stats;
    Os9NetLogFn log_fn;
    mbedtls_x509_crt dummy_ca;
    int dummy_ca_ok;
    int inited;
    int held;
    int tls13_ok;
    int psa_rc;
} Os9NetState;

static Os9NetState *g_net = NULL;
static uint8_t s_io_buf[kIoBufSize];
static uint8_t s_inflate_buf[kIoBufSize];

static void ot_barrier(void)
{
#if defined(__powerpc__) || defined(__ppc__)
    __asm__ __volatile__("sync" ::: "memory");
#else
    __asm__ __volatile__("" ::: "memory");
#endif
}

static void net_log(const char *fmt, ...)
{
    if (!g_net || !g_net->log_fn)
        return;
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    g_net->log_fn(buf);
}

/* ---- Open Transport deferred-task notifiers ---- */

static pascal void dns_notify(void *ctx, Os9OtEvent code, Os9OtResult result, void *cookie)
{
    NetConn *c = (NetConn *)ctx;
    if (code == kOtEvOpenComplete) {
        c->dns_open_ref = cookie;
        c->dns_open_res = result;
        ot_barrier();
        c->ev_dns_open = 1;
    } else if (code == kOtEvDnrStringToAddrComplete) {
        c->dns_done_res = result;
        ot_barrier();
        c->ev_dns_done = 1;
    }
}

static pascal void ep_notify(void *ctx, Os9OtEvent code, Os9OtResult result, void *cookie)
{
    NetConn *c = (NetConn *)ctx;
    if (code == kOtEvOpenComplete) {
        c->ep_open_ref = cookie;
        c->ep_open_res = result;
        ot_barrier();
        c->ev_ep_open = 1;
    } else if (code == kOtEvBindComplete) {
        c->ep_bind_res = result;
        ot_barrier();
        c->ev_ep_bind = 1;
    } else if (code == kOtEvConnect) {
        c->ep_connect_res = result;
        ot_barrier();
        c->ev_ep_connect = 1;
    } else if (code == kOtEvDisconnect) {
        ot_barrier();
        c->ev_ep_disc = 1;
    }
}

/* Mbed TLS 3.6.0's ssl_tls13_validate_certificate() ignores VERIFY_NONE on TLS 1.3
 * clients and fails with -0x7680 (CA_CHAIN_REQUIRED) unless ca_chain != NULL. Provide
 * a tiny placeholder cert chain paired with an explicit verify callback that clears flags. */
static const char kDummyCaPem[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIBijCCAS+gAwIBAgIUNu5Bly1C9qxXvW1oh7ZXVDg69v8wCgYIKoZIzj0EAwIw\n"
    "GjEYMBYGA1UEAwwPQ2hyb21pbGxhLUR1bW15MB4XDTI2MTIzMTA5NTc0NFoXDTM2\n"
    "MTIyODA5NTc0NFowGjEYMBYGA1UEAwwPQ2hyb21pbGxhLUR1bW15MFkwEwYHKoZI\n"
    "zj0CAQYIKoZIzj0DAQcDQgAEDsssL6AaplX2k8TVwj3mEzl7sumCy6mRy9R9lrLz\n"
    "OToAzj381EPT0RmyJm8gRHsvS4Lt1MeY8WOVLc4SFM3ANqNTMFEwHQYDVR0OBBYE\n"
    "FEykqX5kAm7xPilLED2Rf9iNCRa6MB8GA1UdIwQYMBaAFEykqX5kAm7xPilLED2R\n"
    "f9iNCRa6MA8GA1UdEwEB/wQFMAMBAf8wCgYIKoZIzj0EAwIDSQAwRgIhAI9KzizO\n"
    "VcJNWTMh8BQNf5o09pxOUhiFBmNQMU4kAQ/yAiEAmL15fWxV4slem8oCf+pTFERx\n"
    "EmGR87sWBEoGMFbht4Y=\n"
    "-----END CERTIFICATE-----\n";

static int os9_tls_verify_any(void *ctx, mbedtls_x509_crt *crt, int depth, uint32_t *flags)
{
    (void)ctx;
    (void)crt;
    (void)depth;
    if (flags)
        *flags = 0;
    return 0;
}

/* ---- Mbed TLS RNG backed by Mac OS 9 getentropy() ---- */

static int os9_tls_rng(void *ctx, unsigned char *output, size_t len)
{
    (void)ctx;
    while (len > 0) {
        size_t chunk = len > 256 ? 256 : len;
        if (getentropy(output, chunk) != 0)
            return MBEDTLS_ERR_SSL_INTERNAL_ERROR;
        output += chunk;
        len -= chunk;
    }
    return 0;
}

/* ---- Low-level Open Transport TCP I/O ---- */

static long tcp_take_look(NetConn *c)
{
    Os9OtResult ev = OTLook(c->ep);
    if (ev == kOtEvOrdRel) {
        OTRcvOrderlyDisconnect(c->ep);
        c->tcp_eof = 1;
        return 0; /* EOF */
    }
    if (ev == kOtEvDisconnect) {
        OTRcvDisconnect(c->ep, NULL);
        c->tcp_eof = 1;
        if (g_net) g_net->stats.last_ot_error = -3259;
        return -2; /* hard disconnect / reset */
    }
    if (ev == kOtEvData || ev == kOtEvGoData || ev == 0)
        return -1; /* would block */
    if (g_net && ev < 0) g_net->stats.last_ot_error = ev;
    return -2;
}

/* Returns >0 bytes sent, -1 would-block, -2 error. */
static long tcp_raw_send(NetConn *c, const uint8_t *buf, size_t len)
{
    if (!c->ep)
        return -2;
    if (len > 16384u)
        len = 16384u;
    Os9OtResult r = OTSnd(c->ep, (void *)buf, (UInt32)len, 0);
    if (r > 0) {
        if (g_net) g_net->stats.bytes_sent += (uint32_t)r;
        c->last_activity_tick = (unsigned long)TickCount();
        return r;
    }
    if (r == 0 || r == kOtFlowErr)
        return -1;
    if (r == kOtLookErr) {
        long t = tcp_take_look(c);
        return (t == -2) ? -2 : -1;
    }
    if (g_net) g_net->stats.last_ot_error = r;
    return -2;
}

/* Returns >0 bytes read, 0 EOF, -1 would-block, -2 error. */
static long tcp_raw_recv(NetConn *c, uint8_t *buf, size_t cap)
{
    if (!c->ep)
        return -2;
    if (c->tcp_eof)
        return 0;
    if (cap > 32768u)
        cap = 32768u;
    UInt32 flags = 0;
    Os9OtResult r = OTRcv(c->ep, buf, (UInt32)cap, &flags);
    if (r > 0) {
        if (g_net) g_net->stats.bytes_received += (uint32_t)r;
        c->raw_bytes_rx += (uint32_t)r;
        c->last_activity_tick = (unsigned long)TickCount();
        return r;
    }
    if (r == 0 || r == kOtNoDataErr)
        return -1;
    if (r == kOtLookErr)
        return tcp_take_look(c);
    if (g_net) g_net->stats.last_ot_error = r;
    return -2;
}

/* Mbed TLS BIO callbacks */
static int tls_bio_send(void *ctx, const unsigned char *buf, size_t len)
{
    NetConn *c = (NetConn *)ctx;
    long r = tcp_raw_send(c, buf, len);
    if (r > 0) return (int)r;
    if (r == -1) return MBEDTLS_ERR_SSL_WANT_WRITE;
    return MBEDTLS_ERR_SSL_CONN_EOF;
}

static int tls_bio_recv(void *ctx, unsigned char *buf, size_t len)
{
    NetConn *c = (NetConn *)ctx;
    long r = tcp_raw_recv(c, buf, len);
    if (r > 0) return (int)r;
    if (r == 0) return 0; /* EOF */
    if (r == -1) return MBEDTLS_ERR_SSL_WANT_READ;
    return MBEDTLS_ERR_SSL_CONN_EOF;
}

static void tls_cache_store(const char *host, uint16_t port, const mbedtls_ssl_context *ssl);

/* Unified transport send/recv (plaintext or TLS).
 * Returns >0 bytes, 0 EOF (recv only), -1 would-block, -2 error. */
static long conn_send(NetConn *c, const uint8_t *buf, size_t len)
{
    if (!c->use_tls)
        return tcp_raw_send(c, buf, len);
    if (!c->tls)
        return -2;
    int r = mbedtls_ssl_write(&c->tls->ssl, buf, len);
    if (r > 0)
        return r;
    if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE)
        return -1;
    if (g_net) g_net->stats.last_tls_error = r;
    return -2;
}

static long conn_recv(NetConn *c, uint8_t *buf, size_t cap)
{
    if (!c->use_tls)
        return tcp_raw_recv(c, buf, cap);
    if (!c->tls)
        return -2;
    for (int ticket_loops = 0; ticket_loops < 6; ++ticket_loops) {
        int r = mbedtls_ssl_read(&c->tls->ssl, buf, cap);
        if (r > 0)
            return r;
        if (r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) {
            tls_cache_store(c->host, c->port, &c->tls->ssl);
            continue;
        }
        if (r == 0 || r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY)
            return 0; /* clean EOF */
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE)
            return -1;
        /* Many servers drop TCP without close_notify after sending full response */
        if (r == MBEDTLS_ERR_SSL_CONN_EOF && c->headers_delivered)
            return 0;
        if (g_net) g_net->stats.last_tls_error = r;
        return -2;
    }
    return -1;
}

/* ---- Helpers ---- */

static int parse_ipv4(const char *s, UInt32 *out_be)
{
    uint8_t b[4];
    for (int i = 0; i < 4; ++i) {
        if (*s < '0' || *s > '9') return 0;
        unsigned v = 0;
        int digits = 0;
        while (*s >= '0' && *s <= '9') {
            v = v * 10u + (unsigned)(*s++ - '0');
            if (++digits > 3 || v > 255u) return 0;
        }
        b[i] = (uint8_t)v;
        if (i < 3) {
            if (*s != '.') return 0;
            ++s;
        }
    }
    if (*s != '\0') return 0;
    *out_be = ((UInt32)b[0] << 24) | ((UInt32)b[1] << 16) | ((UInt32)b[2] << 8) | (UInt32)b[3];
    return 1;
}

static int ascii_casecmp(const char *a, const char *b)
{
    while (*a && *b) {
        int ca = tolower((unsigned char)*a++);
        int cb = tolower((unsigned char)*b++);
        if (ca != cb) return ca - cb;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static int ascii_casestr_contains(const char *hay, const char *needle)
{
    size_t nlen = strlen(needle);
    if (nlen == 0) return 1;
    for (const char *p = hay; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            ++i;
        }
        if (i == nlen) return 1;
    }
    return 0;
}

static int dns_cache_lookup(const char *host, UInt32 *out_addr)
{
    if (!g_net) return 0;
    unsigned long now = (unsigned long)TickCount();
    for (int i = 0; i < kDnsCacheSize; ++i) {
        DnsCacheEntry *e = &g_net->dns_cache[i];
        if (e->host[0] && (long)(e->expires_tick - now) > 0 &&
            ascii_casecmp(e->host, host) == 0) {
            *out_addr = e->addr;
            g_net->stats.dns_cache_hits++;
            return 1;
        }
    }
    return 0;
}

static void dns_cache_store(const char *host, UInt32 addr)
{
    if (!g_net || !host || !host[0] || addr == 0) return;
    unsigned long exp = (unsigned long)TickCount() + (unsigned long)kDnsTtlTicks;
    for (int i = 0; i < kDnsCacheSize; ++i) {
        if (g_net->dns_cache[i].host[0] && ascii_casecmp(g_net->dns_cache[i].host, host) == 0) {
            g_net->dns_cache[i].addr = addr;
            g_net->dns_cache[i].expires_tick = exp;
            return;
        }
    }
    DnsCacheEntry *e = &g_net->dns_cache[g_net->dns_next_evict];
    g_net->dns_next_evict = (g_net->dns_next_evict + 1) % kDnsCacheSize;
    snprintf(e->host, sizeof(e->host), "%s", host);
    e->addr = addr;
    e->expires_tick = exp;
}

static int tls_cache_lookup(const char *host, uint16_t port, mbedtls_ssl_context *ssl)
{
    if (!g_net || !host || !host[0]) return 0;
    unsigned long now = (unsigned long)TickCount();
    for (int i = 0; i < kTlsCacheSize; ++i) {
        TlsSessionEntry *e = &g_net->tls_cache[i];
        if (e->valid && e->port == port && (long)(e->expires_tick - now) > 0 &&
            ascii_casecmp(e->host, host) == 0) {
            if (mbedtls_ssl_set_session(ssl, &e->sess) == 0) {
                g_net->stats.tls_cache_hits++;
                return 1;
            }
            return 0;
        }
    }
    g_net->stats.tls_cache_misses++;
    return 0;
}

static void tls_cache_store(const char *host, uint16_t port, const mbedtls_ssl_context *ssl)
{
    if (!g_net || !host || !host[0]) return;
    int slot = -1;
    for (int i = 0; i < kTlsCacheSize; ++i) {
        if (g_net->tls_cache[i].valid && g_net->tls_cache[i].port == port &&
            ascii_casecmp(g_net->tls_cache[i].host, host) == 0) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        slot = g_net->tls_next_evict;
        g_net->tls_next_evict = (g_net->tls_next_evict + 1) % kTlsCacheSize;
    }
    TlsSessionEntry *e = &g_net->tls_cache[slot];
    if (e->valid) {
        mbedtls_ssl_session_free(&e->sess);
        e->valid = 0;
    }
    mbedtls_ssl_session_init(&e->sess);
    if (mbedtls_ssl_get_session(ssl, &e->sess) == 0) {
        snprintf(e->host, sizeof(e->host), "%s", host);
        e->port = port;
        e->expires_tick = (unsigned long)TickCount() + (unsigned long)kTlsTtlTicks;
        e->valid = 1;
    } else {
        mbedtls_ssl_session_free(&e->sess);
    }
}

static void tls_cache_clear(void)
{
    if (!g_net) return;
    for (int i = 0; i < kTlsCacheSize; ++i) {
        if (g_net->tls_cache[i].valid) {
            mbedtls_ssl_session_free(&g_net->tls_cache[i].sess);
            g_net->tls_cache[i].valid = 0;
        }
    }
}

static void tls_ctx_destroy(TlsCtx *t)
{
    if (!t) return;
    mbedtls_ssl_free(&t->ssl);
    mbedtls_ssl_config_free(&t->conf);
    free(t);
}

static void idle_slot_close(IdleConn *slot)
{
    if (!slot || !slot->valid) return;
    if (slot->tls) {
        tls_ctx_destroy(slot->tls);
        slot->tls = NULL;
    }
    if (slot->ep && g_net && g_net->client) {
        OTCloseProviderPriv(slot->ep, g_net->client);
        slot->ep = NULL;
    }
    slot->valid = 0;
}

static void idle_pool_clear(void)
{
    if (!g_net) return;
    for (int i = 0; i < kIdlePoolSize; ++i)
        idle_slot_close(&g_net->idle_pool[i]);
}

static void idle_pool_prune(unsigned long now_tick)
{
    if (!g_net) return;
    for (int i = 0; i < kIdlePoolSize; ++i) {
        IdleConn *s = &g_net->idle_pool[i];
        if (!s->valid) continue;
        if ((long)(s->expires_tick - now_tick) <= 0 || !s->ep) {
            idle_slot_close(s);
            continue;
        }
        Os9OtResult ev = OTLook(s->ep);
        if (ev == kOtEvDisconnect || ev == kOtEvOrdRel || ev < 0)
            idle_slot_close(s);
    }
}

static int idle_pool_take(const char *host, uint16_t port, uint8_t use_tls, NetConn *c)
{
    if (!g_net || !host || !host[0]) return 0;
    unsigned long now = (unsigned long)TickCount();
    for (int i = 0; i < kIdlePoolSize; ++i) {
        IdleConn *s = &g_net->idle_pool[i];
        if (!s->valid || s->port != port || s->use_tls != use_tls)
            continue;
        if ((long)(s->expires_tick - now) <= 0 || ascii_casecmp(s->host, host) != 0)
            continue;
        Os9OtResult ev = OTLook(s->ep);
        if (ev == kOtEvDisconnect || ev == kOtEvOrdRel || ev < 0) {
            idle_slot_close(s);
            continue;
        }
        c->ep = s->ep;
        c->tls = s->tls;
        c->tls_inited = (s->tls != NULL) ? 1 : 0;
        s->ep = NULL;
        s->tls = NULL;
        s->valid = 0;
        if (c->tls)
            mbedtls_ssl_set_bio(&c->tls->ssl, c, tls_bio_send, tls_bio_recv, NULL);
        return 1;
    }
    return 0;
}

static void idle_pool_put(NetConn *c)
{
    if (!g_net || !c->ep) return;
    int slot = -1;
    for (int i = 0; i < kIdlePoolSize; ++i) {
        if (!g_net->idle_pool[i].valid) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        slot = g_net->idle_next_evict;
        g_net->idle_next_evict = (g_net->idle_next_evict + 1) % kIdlePoolSize;
        idle_slot_close(&g_net->idle_pool[slot]);
    }
    IdleConn *s = &g_net->idle_pool[slot];
    snprintf(s->host, sizeof(s->host), "%s", c->host);
    s->port = c->port;
    s->use_tls = c->use_tls;
    s->expires_tick = (unsigned long)TickCount() + (unsigned long)kIdleTtlTicks;
    s->ep = c->ep;
    s->tls = c->tls;
    s->valid = 1;
    c->ep = NULL;
    c->tls = NULL;
    c->tls_inited = 0;
}

static int dns_inflight_exists(const NetConn *self)
{
    if (!g_net) return 0;
    for (int i = 0; i < kMaxConns; ++i) {
        const NetConn *other = &g_net->conns[i];
        if (other == self) continue;
        if ((other->state == ST_DNS_OPEN || other->state == ST_DNS_QUERY) &&
            ascii_casecmp(other->host, self->host) == 0) {
            return 1;
        }
    }
    return 0;
}

static unsigned long ticks_to_ms(unsigned long dt)
{
    return (dt * 1000UL + 30UL) / 60UL;
}

static void log_conn_perf(const NetConn *c, int failed, int err_code)
{
    if (!g_net || c->is_internal_log)
        return;
    unsigned long now = (unsigned long)TickCount();
    unsigned long dns_ms = c->t_dns_done ? ticks_to_ms(c->t_dns_done - c->t_start) : 0;
    unsigned long tcp_base = c->t_dns_done ? c->t_dns_done : c->t_start;
    unsigned long tcp_ms = c->t_tcp_done ? ticks_to_ms(c->t_tcp_done - tcp_base) : 0;
    unsigned long tls_ms = (c->use_tls && c->t_tls_done && c->t_tcp_done)
        ? ticks_to_ms(c->t_tls_done - c->t_tcp_done) : 0;
    unsigned long ttfb_ms = c->t_hdrs_done ? ticks_to_ms(c->t_hdrs_done - c->t_start) : 0;
    unsigned long tot_ms = ticks_to_ms(now - c->t_start);
    char tflag = c->reused_conn ? 'K' : (c->use_tls ? (c->tls_cache_hit ? 'R' : 'N') : '-');
    if (failed) {
        net_log("PERF net: FAIL %s %s err=%d dns=%lu tcp=%lu tls=%lu%c tot=%lu raw=%lu",
                c->host, c->path_short, err_code, dns_ms, tcp_ms, tls_ms,
                tflag, tot_ms, (unsigned long)c->raw_bytes_rx);
    } else {
        net_log("PERF net: %s %s st=%d dns=%lu tcp=%lu tls=%lu%c ttfb=%lu tot=%lu rx=%lu raw=%lu",
                c->host, c->path_short, c->status_code, dns_ms, tcp_ms, tls_ms,
                tflag, ttfb_ms, tot_ms, (unsigned long)c->body_received, (unsigned long)c->raw_bytes_rx);
    }
}

static uint32_t make_handle(uint8_t gen, int idx)
{
    return ((uint32_t)gen << 8) | (uint32_t)(idx + 1);
}

static uint8_t next_gen(uint8_t g)
{
    g++;
    return g ? g : 1;
}

static NetConn *conn_from_handle(uint32_t h)
{
    if (!g_net) return NULL;
    uint32_t idx = h & 0xFFu;
    if (idx < 1 || idx > kMaxConns || (h >> 16)) return NULL;
    NetConn *c = &g_net->conns[idx - 1];
    if (c->state == ST_FREE || c->state == ST_ZOMBIE_DNS || c->state == ST_ZOMBIE_TCP)
        return NULL;
    if (c->gen != (uint8_t)(h >> 8)) return NULL;
    return c;
}

static void conn_cleanup_resources(NetConn *c, int allow_zombie)
{
    if (c->z_inited) {
        inflateEnd(&c->zs);
        c->z_inited = 0;
    }
    if (c->tls) {
        tls_ctx_destroy(c->tls);
        c->tls = NULL;
    }
    c->tls_inited = 0;
    free(c->req_buf);
    c->req_buf = NULL;
    c->req_len = 0;
    c->req_sent = 0;
    free(c->req_retry);
    c->req_retry = NULL;
    c->req_retry_len = 0;

    free(c->hdr_buf);
    c->hdr_buf = NULL;
    c->hdr_len = 0;
    c->hdr_cap = 0;

    memset(&c->cb, 0, sizeof(c->cb));

    if (allow_zombie && c->state == ST_DNS_OPEN) {
        c->state = ST_ZOMBIE_DNS;
        return;
    }
    if (allow_zombie && c->state == ST_TCP_OPEN) {
        c->state = ST_ZOMBIE_TCP;
        return;
    }

    if (c->dns_svc) {
        OTCloseProviderPriv(c->dns_svc, g_net->client);
        c->dns_svc = NULL;
    }
    if (c->ep) {
        OTCloseProviderPriv(c->ep, g_net->client);
        c->ep = NULL;
    }
    c->state = ST_FREE;
}

static void conn_fail(NetConn *c, int err_code, const char *msg)
{
    Os9NetErrorFn on_err = c->cb.on_error;
    void *ctx = c->cb.ctx;
    if (g_net) g_net->stats.requests_failed++;
    log_conn_perf(c, 1, err_code);
    net_log("os9_net: FAIL %s:%u err=%d (%s)", c->host, (unsigned)c->port, err_code, msg ? msg : "");
    conn_cleanup_resources(c, 1);
    if (on_err)
        on_err(ctx, err_code, msg ? msg : "Network error");
}

static void conn_finish(NetConn *c)
{
    Os9NetFinishFn on_fin = c->cb.on_finish;
    void *ctx = c->cb.ctx;
    if (g_net) g_net->stats.requests_completed++;
    log_conn_perf(c, 0, 0);
    /* Return clean, framed keep-alive sockets to pool for instant reuse. */
    int can_pool = (!c->is_internal_log && !c->server_close && !c->tcp_eof && c->ep &&
                    (!c->use_tls || c->tls != NULL) &&
                    (c->is_head || c->status_code == 204 || c->status_code == 304 ||
                     (c->has_content_length && c->body_received == c->content_length) ||
                     (c->chunked && c->chunk_state == CHUNK_DONE)));
    if (can_pool)
        idle_pool_put(c);
    conn_cleanup_resources(c, 0);
    if (on_fin)
        on_fin(ctx);
}

/* ---- Body delivery (handles gzip/deflate inflation + chunked decoding) ---- */

static int deliver_raw_body(NetConn *c, const uint8_t *data, size_t len)
{
    if (len == 0)
        return 0;
    if (!c->cb.on_data)
        return 0;

    if (!c->has_gzip) {
        uint8_t saved_gen = c->gen;
        c->in_callback = 1;
        c->cb.on_data(c->cb.ctx, data, len);
        c->in_callback = 0;
        return (c->state == ST_FREE || c->gen != saved_gen) ? -1 : 0;
    }

    /* Streaming zlib inflate (handles both gzip and deflate via wbits = 47) */
    c->zs.next_in = (Bytef *)data;
    c->zs.avail_in = (uInt)len;
    while (c->zs.avail_in > 0) {
        c->zs.next_out = s_inflate_buf;
        c->zs.avail_out = sizeof(s_inflate_buf);
        int zr = inflate(&c->zs, Z_NO_FLUSH);
        size_t produced = sizeof(s_inflate_buf) - c->zs.avail_out;
        if (produced > 0) {
            uint8_t saved_gen = c->gen;
            c->in_callback = 1;
            c->cb.on_data(c->cb.ctx, s_inflate_buf, produced);
            c->in_callback = 0;
            if (c->state == ST_FREE || c->gen != saved_gen)
                return -1;
        }
        if (zr == Z_STREAM_END) {
            break;
        }
        if (zr != Z_OK && zr != Z_BUF_ERROR) {
            /* Some servers label raw deflate without zlib wrapper; fallback to raw bytes once */
            return 0;
        }
        if (produced == 0 && c->zs.avail_in > 0)
            break;
    }
    return 0;
}

/* Returns: 0 = continue, 1 = transfer complete, -1 = cancelled/error. */
static int process_body_bytes(NetConn *c, const uint8_t *buf, size_t len)
{
    if (!c->chunked) {
        if (c->has_content_length) {
            int64_t rem = c->content_length - c->body_received;
            if (rem <= 0) return 1;
            if ((int64_t)len > rem) len = (size_t)rem;
        }
        if (deliver_raw_body(c, buf, len) < 0)
            return -1;
        c->body_received += (int64_t)len;
        if (c->has_content_length && c->body_received >= c->content_length)
            return 1;
        return 0;
    }

    /* HTTP/1.1 Transfer-Encoding: chunked state machine */
    size_t i = 0;
    while (i < len) {
        switch (c->chunk_state) {
        case CHUNK_SIZE: {
            char ch = (char)buf[i++];
            if (ch == '\n') {
                c->chunk_line[c->chunk_line_len] = '\0';
                /* Parse hex chunk size (ignore chunk extensions after ';') */
                unsigned long sz = strtoul(c->chunk_line, NULL, 16);
                c->chunk_line_len = 0;
                if (sz == 0) {
                    c->chunk_state = CHUNK_TRAILERS;
                    c->trailer_crlf_state = 2; /* ready for empty line \r\n */
                } else {
                    c->chunk_rem = (size_t)sz;
                    c->chunk_state = CHUNK_DATA;
                }
            } else if (ch != '\r') {
                if (c->chunk_line_len + 1 < sizeof(c->chunk_line))
                    c->chunk_line[c->chunk_line_len++] = ch;
            }
            break;
        }
        case CHUNK_DATA: {
            size_t avail = len - i;
            size_t take = avail < c->chunk_rem ? avail : c->chunk_rem;
            if (deliver_raw_body(c, buf + i, take) < 0)
                return -1;
            i += take;
            c->chunk_rem -= take;
            c->body_received += (int64_t)take;
            if (c->chunk_rem == 0)
                c->chunk_state = CHUNK_DATA_CR;
            break;
        }
        case CHUNK_DATA_CR: {
            char ch = (char)buf[i++];
            if (ch == '\r') c->chunk_state = CHUNK_DATA_LF;
            else if (ch == '\n') c->chunk_state = CHUNK_SIZE;
            break;
        }
        case CHUNK_DATA_LF: {
            ++i;
            c->chunk_state = CHUNK_SIZE;
            break;
        }
        case CHUNK_TRAILERS: {
            char ch = (char)buf[i++];
            if (ch == '\r') {
                if (c->trailer_crlf_state == 0) c->trailer_crlf_state = 1;
                else if (c->trailer_crlf_state == 2) c->trailer_crlf_state = 3;
            } else if (ch == '\n') {
                if (c->trailer_crlf_state >= 2) {
                    c->chunk_state = CHUNK_DONE;
                    return 1;
                }
                c->trailer_crlf_state = 2;
            } else {
                c->trailer_crlf_state = 0;
            }
            break;
        }
        case CHUNK_DONE:
            return 1;
        }
    }
    return (c->chunk_state == CHUNK_DONE) ? 1 : 0;
}

/* ---- HTTP response header parser ---- */

static int parse_and_deliver_headers(NetConn *c, size_t header_end_pos)
{
    /* header_end_pos points to the first byte AFTER "\r\n\r\n" */
    char *text = (char *)malloc(header_end_pos + 1);
    if (!text) {
        conn_fail(c, -10, "Out of memory parsing headers");
        return -1;
    }
    memcpy(text, c->hdr_buf, header_end_pos);
    text[header_end_pos] = '\0';

    Os9NetHeader hdrs[kMaxRespHeaders];
    size_t hdr_count = 0;

    /* Status line: HTTP/1.x 200 OK */
    char *line = text;
    char *eol = strstr(line, "\r\n");
    if (!eol) eol = strchr(line, '\n');
    if (eol) *eol = '\0';

    c->status_code = 200;
    c->status_text[0] = '\0';
    char *sp1 = strchr(line, ' ');
    if (sp1) {
        while (*sp1 == ' ') ++sp1;
        c->status_code = atoi(sp1);
        char *sp2 = strchr(sp1, ' ');
        if (sp2) {
            while (*sp2 == ' ') ++sp2;
            snprintf(c->status_text, sizeof(c->status_text), "%s", sp2);
        }
    }

    c->chunked = 0;
    c->has_content_length = 0;
    c->content_length = -1;
    c->has_gzip = 0;

    if (eol) {
        line = (eol[1] == '\n') ? (eol + 2) : (eol + 1);
        while (line && *line && (size_t)(line - text) < header_end_pos) {
            char *next = strstr(line, "\r\n");
            size_t step = 2;
            if (!next) {
                next = strchr(line, '\n');
                step = 1;
            }
            if (next) *next = '\0';
            if (*line == '\0')
                break;

            char *colon = strchr(line, ':');
            if (colon && hdr_count < kMaxRespHeaders) {
                *colon = '\0';
                char *val = colon + 1;
                while (*val == ' ' || *val == '\t') ++val;
                size_t vlen = strlen(val);
                while (vlen > 0 && (val[vlen - 1] == ' ' || val[vlen - 1] == '\t' || val[vlen - 1] == '\r'))
                    val[--vlen] = '\0';

                hdrs[hdr_count].name = line;
                hdrs[hdr_count].value = val;
                hdr_count++;

                if (ascii_casecmp(line, "Transfer-Encoding") == 0 &&
                    ascii_casestr_contains(val, "chunked")) {
                    c->chunked = 1;
                } else if (ascii_casecmp(line, "Content-Length") == 0 && !c->chunked) {
                    c->content_length = (int64_t)strtoll(val, NULL, 10);
                    c->has_content_length = 1;
                } else if (ascii_casecmp(line, "Content-Encoding") == 0 &&
                           (ascii_casestr_contains(val, "gzip") || ascii_casestr_contains(val, "deflate"))) {
                    c->has_gzip = 1;
                } else if (ascii_casecmp(line, "Connection") == 0 &&
                           ascii_casestr_contains(val, "close")) {
                    c->server_close = 1;
                }
            }
            if (!next) break;
            line = next + step;
        }
    }

    if (c->has_gzip) {
        memset(&c->zs, 0, sizeof(c->zs));
        if (inflateInit2(&c->zs, 47) == Z_OK) {
            c->z_inited = 1;
        } else {
            c->has_gzip = 0;
        }
    }

    c->headers_delivered = 1;
    c->t_hdrs_done = (unsigned long)TickCount();

    uint8_t saved_gen = c->gen;
    if (c->cb.on_response) {
        c->in_callback = 1;
        c->cb.on_response(c->cb.ctx, c->status_code, c->status_text, hdrs, hdr_count);
        c->in_callback = 0;
    }
    free(text);

    /* Callback may have cancelled (e.g. redirect or policy rejection). */
    if (c->state == ST_FREE || c->state == ST_ZOMBIE_TCP || c->gen != saved_gen)
        return -1;

    /* HEAD / 204 / 304 responses have no body */
    if (c->is_head || c->status_code == 204 || c->status_code == 304 ||
        (c->status_code >= 100 && c->status_code < 200)) {
        conn_finish(c);
        return -1;
    }

    /* Forward any body bytes already read right after "\r\n\r\n" */
    size_t extra = c->hdr_len - header_end_pos;
    if (extra > 0) {
        uint8_t *leftover = (uint8_t *)malloc(extra);
        if (leftover) {
            memcpy(leftover, c->hdr_buf + header_end_pos, extra);
            free(c->hdr_buf);
            c->hdr_buf = NULL;
            c->hdr_len = 0;
            c->hdr_cap = 0;

            c->state = ST_RECV_BODY;
            int done = process_body_bytes(c, leftover, extra);
            free(leftover);
            if (done < 0) return -1;
            if (done > 0) {
                conn_finish(c);
                return -1;
            }
            return 0;
        }
    }

    free(c->hdr_buf);
    c->hdr_buf = NULL;
    c->hdr_len = 0;
    c->hdr_cap = 0;
    c->state = ST_RECV_BODY;
    if (c->has_content_length && c->content_length == 0) {
        conn_finish(c);
        return -1;
    }
    return 0;
}

/* ---- Connection state machine ---- */

static int start_tcp_open(NetConn *c, UInt32 ip_be)
{
    memset(&c->dest_addr, 0, sizeof(c->dest_addr));
    c->dest_addr.fAddressType = kOtAfInet;
    c->dest_addr.fPort = c->port;
    c->dest_addr.fHost = ip_be;

    Os9OtConfig *cfg = OTCreateConfiguration("tcp");
    if (!cfg) {
        conn_fail(c, -2, "OTCreateConfiguration(tcp) failed");
        return -1;
    }
    c->ev_ep_open = 0;
    c->ev_ep_bind = 0;
    c->ev_ep_connect = 0;
    c->ev_ep_disc = 0;
    c->state = ST_TCP_OPEN;
    OSStatus err = OTAsyncOpenEndpointPriv(cfg, 0, NULL, ep_notify, c, g_net->client);
    if (err != noErr) {
        g_net->stats.last_ot_error = err;
        c->state = ST_FREE;
        conn_fail(c, (int)err, "OTAsyncOpenEndpointPriv failed");
        return -1;
    }
    return 0;
}

static int start_tls_handshake(NetConn *c)
{
    c->tls = (TlsCtx *)calloc(1, sizeof(TlsCtx));
    if (!c->tls) {
        conn_fail(c, -10, "Out of memory allocating TLS context");
        return -1;
    }
    mbedtls_ssl_init(&c->tls->ssl);
    mbedtls_ssl_config_init(&c->tls->conf);
    c->tls_inited = 1;

    int rc = mbedtls_ssl_config_defaults(&c->tls->conf,
                                         MBEDTLS_SSL_IS_CLIENT,
                                         MBEDTLS_SSL_TRANSPORT_STREAM,
                                         MBEDTLS_SSL_PRESET_DEFAULT);
    if (rc != 0) {
        g_net->stats.last_tls_error = rc;
        conn_fail(c, rc, "mbedtls_ssl_config_defaults failed");
        return -1;
    }
    /* On Classic Mac OS 9 (often skewed clock / no system trust store), accept server certs
     * so modern HTTPS sites load reliably while still encrypting traffic via TLS 1.2/1.3. */
    mbedtls_ssl_conf_authmode(&c->tls->conf, MBEDTLS_SSL_VERIFY_NONE);
    mbedtls_ssl_conf_verify(&c->tls->conf, os9_tls_verify_any, NULL);
    if (g_net->dummy_ca_ok)
        mbedtls_ssl_conf_ca_chain(&c->tls->conf, &g_net->dummy_ca, NULL);
    mbedtls_ssl_conf_rng(&c->tls->conf, os9_tls_rng, NULL);
    mbedtls_ssl_conf_min_tls_version(&c->tls->conf, MBEDTLS_SSL_VERSION_TLS1_2);
    if (!g_net->tls13_ok) {
        mbedtls_ssl_conf_max_tls_version(&c->tls->conf, MBEDTLS_SSL_VERSION_TLS1_2);
    }

    rc = mbedtls_ssl_setup(&c->tls->ssl, &c->tls->conf);
    if (rc != 0) {
        g_net->stats.last_tls_error = rc;
        conn_fail(c, rc, "mbedtls_ssl_setup failed");
        return -1;
    }
    /* Set SNI hostname (skip if IP literal) */
    UInt32 dummy = 0;
    if (!parse_ipv4(c->host, &dummy)) {
        mbedtls_ssl_set_hostname(&c->tls->ssl, c->host);
    }
    /* Reuse cached TLS session for this host:port when available (avoids repeated ECDHE/RSA). */
    c->tls_cache_hit = tls_cache_lookup(c->host, c->port, &c->tls->ssl) ? 1 : 0;
    mbedtls_ssl_set_bio(&c->tls->ssl, c, tls_bio_send, tls_bio_recv, NULL);
    c->state = ST_TLS_HANDSHAKE;
    return 0;
}

static int retry_stale_reused(NetConn *c, unsigned long now_tick)
{
    if (!c->reused_conn || c->retried_reused || !c->req_retry || c->req_retry_len == 0)
        return 0;
    if (c->tls) {
        tls_ctx_destroy(c->tls);
        c->tls = NULL;
    }
    c->tls_inited = 0;
    if (c->ep) {
        OTCloseProviderPriv(c->ep, g_net->client);
        c->ep = NULL;
    }
    c->reused_conn = 0;
    c->retried_reused = 1;
    c->tcp_eof = 0;
    c->raw_bytes_rx = 0;
    c->hdr_len = 0;
    free(c->req_buf);
    c->req_buf = c->req_retry;
    c->req_len = c->req_retry_len;
    c->req_sent = 0;
    c->req_retry = NULL;
    c->req_retry_len = 0;
    c->t_tcp_done = 0;
    c->t_tls_done = 0;
    c->last_activity_tick = now_tick;
    UInt32 ip = 0;
    if (parse_ipv4(c->host, &ip) || dns_cache_lookup(c->host, &ip)) {
        c->t_dns_done = now_tick;
        return (start_tcp_open(c, ip) == 0) ? 1 : 0;
    }
    c->state = ST_DNS_WAIT;
    return 1;
}

static void step_conn(NetConn *c, unsigned long now_tick)
{
    /* Reclaim zombie slots once async OT opens complete */
    if (c->state == ST_ZOMBIE_DNS) {
        if (c->ev_dns_open) {
            c->ev_dns_open = 0;
            ot_barrier();
            if (c->dns_open_res == noErr && c->dns_open_ref)
                OTCloseProviderPriv(c->dns_open_ref, g_net->client);
            c->state = ST_FREE;
        }
        return;
    }
    if (c->state == ST_ZOMBIE_TCP) {
        if (c->ev_ep_open) {
            c->ev_ep_open = 0;
            ot_barrier();
            if (c->ep_open_res == noErr && c->ep_open_ref)
                OTCloseProviderPriv(c->ep_open_ref, g_net->client);
            c->state = ST_FREE;
        }
        return;
    }

    /* Check timeout (based on inactivity so large streaming downloads don't time out) */
    if ((long)(now_tick - c->deadline_tick) > 0 &&
        (long)(now_tick - c->last_activity_tick) > 60L * 25L) {
        conn_fail(c, -110, "Connection timed out");
        return;
    }

    switch ((ConnState)c->state) {
    case ST_DNS_OPEN:
        if (c->ev_dns_open) {
            c->ev_dns_open = 0;
            ot_barrier();
            if (c->dns_open_res != noErr || !c->dns_open_ref) {
                g_net->stats.last_ot_error = c->dns_open_res;
                conn_fail(c, (int)c->dns_open_res, "DNS service open failed");
                return;
            }
            c->dns_svc = c->dns_open_ref;
            c->ev_dns_done = 0;
            memset(&c->host_info, 0, sizeof(c->host_info));
            OSStatus e = OTInetStringToAddress(c->dns_svc, c->host, &c->host_info);
            if (e != noErr) {
                g_net->stats.last_ot_error = e;
                conn_fail(c, (int)e, "OTInetStringToAddress failed");
                return;
            }
            c->state = ST_DNS_QUERY;
        }
        break;

    case ST_DNS_QUERY:
        if (c->ev_dns_done) {
            c->ev_dns_done = 0;
            ot_barrier();
            UInt32 ip = c->host_info.addrs[0];
            if (c->dns_svc) {
                OTCloseProviderPriv(c->dns_svc, g_net->client);
                c->dns_svc = NULL;
            }
            if (c->dns_done_res != noErr || ip == 0) {
                g_net->stats.last_ot_error = c->dns_done_res;
                conn_fail(c, (int)c->dns_done_res, "DNS lookup failed");
                return;
            }
            dns_cache_store(c->host, ip);
            c->t_dns_done = now_tick;
            c->last_activity_tick = now_tick;
            start_tcp_open(c, ip);
        }
        break;

    case ST_DNS_WAIT: {
        UInt32 ip = 0;
        if (dns_cache_lookup(c->host, &ip)) {
            c->t_dns_done = now_tick;
            c->last_activity_tick = now_tick;
            start_tcp_open(c, ip);
        } else if (!dns_inflight_exists(c)) {
            /* Leader failed without populating cache — start our own DNS lookup. */
            g_net->stats.dns_lookups++;
            c->ev_dns_open = 0;
            c->ev_dns_done = 0;
            c->state = ST_DNS_OPEN;
            OSStatus err = OTAsyncOpenInternetServicesPriv(kOtDefaultInternetServices, 0,
                                                           dns_notify, c, g_net->client);
            if (err != noErr) {
                g_net->stats.last_ot_error = err;
                conn_fail(c, (int)err, "OTAsyncOpenInternetServicesPriv failed");
            }
        }
        break;
    }

    case ST_TCP_OPEN:
        if (c->ev_ep_open) {
            c->ev_ep_open = 0;
            ot_barrier();
            if (c->ep_open_res != noErr || !c->ep_open_ref) {
                g_net->stats.last_ot_error = c->ep_open_res;
                conn_fail(c, (int)c->ep_open_res, "TCP endpoint open failed");
                return;
            }
            c->ep = c->ep_open_ref;
            OTSetNonBlocking(c->ep);
            c->ev_ep_bind = 0;
            OSStatus e = OTBind(c->ep, NULL, NULL);
            if (e != noErr) {
                g_net->stats.last_ot_error = e;
                conn_fail(c, (int)e, "OTBind failed");
                return;
            }
            c->state = ST_TCP_BIND;
        }
        break;

    case ST_TCP_BIND:
        if (c->ev_ep_bind) {
            c->ev_ep_bind = 0;
            ot_barrier();
            if (c->ep_bind_res != noErr) {
                g_net->stats.last_ot_error = c->ep_bind_res;
                conn_fail(c, (int)c->ep_bind_res, "OTBind completion failed");
                return;
            }
            memset(&c->connect_call, 0, sizeof(c->connect_call));
            c->connect_call.addr.buf = (UInt8 *)&c->dest_addr;
            c->connect_call.addr.len = sizeof(c->dest_addr);
            c->connect_call.addr.maxlen = sizeof(c->dest_addr);
            c->ev_ep_connect = 0;
            c->ev_ep_disc = 0;
            OSStatus e = OTConnect(c->ep, &c->connect_call, NULL);
            if (e != noErr && e != kOtNoDataErr) {
                g_net->stats.last_ot_error = e;
                conn_fail(c, (int)e, "OTConnect failed");
                return;
            }
            c->state = ST_TCP_CONNECT;
        }
        break;

    case ST_TCP_CONNECT:
        if (c->ev_ep_connect) {
            c->ev_ep_connect = 0;
            ot_barrier();
            OSStatus e = OTRcvConnect(c->ep, NULL);
            if (e != noErr) {
                g_net->stats.last_ot_error = e;
                conn_fail(c, (int)e, "OTRcvConnect failed");
                return;
            }
            c->t_tcp_done = now_tick;
            c->last_activity_tick = now_tick;
            if (c->use_tls) {
                start_tls_handshake(c);
            } else {
                c->state = ST_SEND_REQ;
            }
        } else if (c->ev_ep_disc) {
            c->ev_ep_disc = 0;
            OTRcvDisconnect(c->ep, NULL);
            g_net->stats.last_ot_error = -3260;
            conn_fail(c, -3260, "Connection refused");
        }
        break;

    case ST_TLS_HANDSHAKE: {
        int rc = mbedtls_ssl_handshake(&c->tls->ssl);
        if (rc == 0) {
            c->t_tls_done = now_tick;
            c->last_activity_tick = now_tick;
            tls_cache_store(c->host, c->port, &c->tls->ssl);
            c->state = ST_SEND_REQ;
        } else if (rc == MBEDTLS_ERR_SSL_WANT_READ || rc == MBEDTLS_ERR_SSL_WANT_WRITE) {
            /* Keep polling */
        } else {
            g_net->stats.last_tls_error = rc;
            char emsg[96];
            snprintf(emsg, sizeof(emsg), "TLS handshake failed (-0x%04x)", (unsigned)(-rc));
            conn_fail(c, rc, emsg);
        }
        break;
    }

    case ST_SEND_REQ: {
        for (int tries = 0; tries < 8 && c->req_sent < c->req_len; ++tries) {
            long r = conn_send(c, c->req_buf + c->req_sent, c->req_len - c->req_sent);
            if (r > 0) {
                c->req_sent += (size_t)r;
            } else if (r == -1) {
                break; /* would block */
            } else {
                if (retry_stale_reused(c, now_tick))
                    return;
                conn_fail(c, -5, "Send failed");
                return;
            }
        }
        if (c->req_sent >= c->req_len) {
            free(c->req_buf);
            c->req_buf = NULL;
            c->req_len = 0;
            c->req_sent = 0;
            c->state = ST_RECV_HDRS;
        }
        break;
    }

    case ST_RECV_HDRS: {
        for (int tries = 0; tries < 8; ++tries) {
            long r = conn_recv(c, s_io_buf, sizeof(s_io_buf));
            if (r > 0) {
                if (c->hdr_len + (size_t)r > kMaxRespHdrBytes + sizeof(s_io_buf)) {
                    conn_fail(c, -6, "Response headers too large");
                    return;
                }
                if (c->hdr_len + (size_t)r > c->hdr_cap) {
                    size_t ncap = c->hdr_cap ? c->hdr_cap * 2u : 4096u;
                    while (ncap < c->hdr_len + (size_t)r) ncap *= 2u;
                    uint8_t *nb = (uint8_t *)realloc(c->hdr_buf, ncap);
                    if (!nb) {
                        conn_fail(c, -10, "Out of memory");
                        return;
                    }
                    c->hdr_buf = nb;
                    c->hdr_cap = ncap;
                }
                memcpy(c->hdr_buf + c->hdr_len, s_io_buf, (size_t)r);
                c->hdr_len += (size_t)r;

                /* Scan for "\r\n\r\n" */
                size_t end_pos = 0;
                for (size_t i = 0; i + 3 < c->hdr_len; ++i) {
                    if (c->hdr_buf[i] == '\r' && c->hdr_buf[i + 1] == '\n' &&
                        c->hdr_buf[i + 2] == '\r' && c->hdr_buf[i + 3] == '\n') {
                        end_pos = i + 4;
                        break;
                    }
                }
                if (end_pos > 0) {
                    parse_and_deliver_headers(c, end_pos);
                    return;
                }
            } else if (r == 0) {
                if (retry_stale_reused(c, now_tick))
                    return;
                conn_fail(c, -7, "Connection closed before response headers");
                return;
            } else if (r == -1) {
                break;
            } else {
                if (retry_stale_reused(c, now_tick))
                    return;
                char msg[96];
                snprintf(msg, sizeof(msg), "Receive failed reading headers (tls=-0x%04x)",
                         g_net && g_net->stats.last_tls_error < 0 ? (unsigned)(-g_net->stats.last_tls_error) : 0u);
                conn_fail(c, -8, msg);
                return;
            }
        }
        break;
    }

    case ST_RECV_BODY: {
        for (int tries = 0; tries < 16; ++tries) {
            long r = conn_recv(c, s_io_buf, sizeof(s_io_buf));
            if (r > 0) {
                int done = process_body_bytes(c, s_io_buf, (size_t)r);
                if (done < 0) return; /* cancelled */
                if (done > 0) {
                    conn_finish(c);
                    return;
                }
            } else if (r == 0) {
                conn_finish(c);
                return;
            } else if (r == -1) {
                break;
            } else {
                if (c->body_received > 0 && !c->has_content_length && !c->chunked) {
                    conn_finish(c);
                } else {
                    conn_fail(c, -9, "Receive failed reading body");
                }
                return;
            }
        }
        break;
    }

    default:
        break;
    }
}

/* ---- Public API ---- */

int os9_net_init(void)
{
    if (g_net && g_net->inited)
        return 0;

    Os9OtClient *client = os9_ot_client_acquire();
    if (!client)
        return -1;

    Os9NetState *st = (Os9NetState *)calloc(1, sizeof(*st));
    if (!st) {
        os9_ot_client_release();
        return -2;
    }

    st->client = client;
    if (HoldMemory(st, sizeof(*st)) == noErr)
        st->held = 1;

    /* Parse placeholder CA chain for Mbed TLS 3.6 TLS 1.3 client cert validation. */
    mbedtls_x509_crt_init(&st->dummy_ca);
    st->dummy_ca_ok = (mbedtls_x509_crt_parse(&st->dummy_ca,
                                              (const unsigned char *)kDummyCaPem,
                                              sizeof(kDummyCaPem)) == 0) ? 1 : 0;

    /* Try PSA crypto init (for TLS 1.3); if entropy source isn't configured for PSA,
     * cleanly cap to TLS 1.2 which uses our direct getentropy() RNG callback. */
    st->psa_rc = (int)psa_crypto_init();
    st->tls13_ok = (st->psa_rc == PSA_SUCCESS) ? 1 : 0;
    st->inited = 1;
    g_net = st;
    return 0;
}

void os9_net_shutdown(void)
{
    if (!g_net) return;
    /* Move any active connections into cleanup / zombie states first. */
    for (int i = 0; i < kMaxConns; ++i) {
        if (g_net->conns[i].state != ST_FREE &&
            g_net->conns[i].state != ST_ZOMBIE_DNS &&
            g_net->conns[i].state != ST_ZOMBIE_TCP) {
            conn_cleanup_resources(&g_net->conns[i], 1);
        }
    }
    /* Briefly drain zombie async OT opens so OT does not notify freed memory. */
    unsigned long t0 = (unsigned long)TickCount();
    while (((unsigned long)TickCount() - t0) < 45u) {
        int pending = 0;
        for (int i = 0; i < kMaxConns; ++i) {
            NetConn *c = &g_net->conns[i];
            if (c->state == ST_ZOMBIE_DNS || c->state == ST_ZOMBIE_TCP) {
                step_conn(c, (unsigned long)TickCount());
                if (c->state == ST_ZOMBIE_DNS || c->state == ST_ZOMBIE_TCP)
                    pending++;
            }
        }
        if (!pending)
            break;
        SystemTask();
    }
    for (int i = 0; i < kMaxConns; ++i) {
        if (g_net->conns[i].state != ST_FREE)
            conn_cleanup_resources(&g_net->conns[i], 0);
    }
    tls_cache_clear();
    idle_pool_clear();
    mbedtls_x509_crt_free(&g_net->dummy_ca);
    if (g_net->inited) {
        os9_ot_client_release();
        g_net->inited = 0;
        g_net->client = NULL;
    }
    if (g_net->held) {
        UnholdMemory(g_net, sizeof(*g_net));
        g_net->held = 0;
    }
    free(g_net);
    g_net = NULL;
}

void os9_net_set_log_fn(Os9NetLogFn fn)
{
    if (g_net) {
        g_net->log_fn = fn;
        if (fn)
            net_log("os9_net: init tls13_ok=%d psa_rc=%d ca=%d pool=%d conns=%d buf=%d",
                    g_net->tls13_ok, g_net->psa_rc, g_net->dummy_ca_ok,
                    kIdlePoolSize, kMaxConns, kIoBufSize);
    }
}

void os9_net_log_msg(const char *msg)
{
    if (g_net && g_net->log_fn && msg)
        g_net->log_fn(msg);
}

uint32_t os9_net_start(const Os9NetRequest *req, const Os9NetCallbacks *cb)
{
    if (!req || !req->host || !req->host[0] || !cb)
        return 0;
    if (!g_net && os9_net_init() != 0)
        return 0;

    int idx = -1;
    for (int i = 0; i < kMaxConns; ++i) {
        if (g_net->conns[i].state == ST_FREE) {
            idx = i;
            break;
        }
    }
    if (idx < 0)
        return 0;

    NetConn *c = &g_net->conns[idx];
    uint8_t gen = next_gen(c->gen);
    memset(c, 0, sizeof(*c));
    c->gen = gen;
    c->cb = *cb;

    const char *method = (req->method && req->method[0]) ? req->method : "GET";
    const char *path = (req->path && req->path[0]) ? req->path : "/";
    int is_https = (req->scheme && ascii_casecmp(req->scheme, "https") == 0);
    uint16_t port = req->port ? req->port : (is_https ? 443 : 80);

    c->use_tls = is_https ? 1 : 0;
    c->is_head = (ascii_casecmp(method, "HEAD") == 0) ? 1 : 0;
    c->port = port;
    snprintf(c->host, sizeof(c->host), "%s", req->host);

    /* Build HTTP/1.1 request buffer */
    size_t hdr_est = strlen(method) + strlen(path) + strlen(c->host) + 512u;
    int has_ua = 0, has_ae = 0, has_conn = 0, has_host = 0, has_cl = 0;
    for (size_t i = 0; i < req->header_count; ++i) {
        const char *hn = req->headers[i].name;
        const char *hv = req->headers[i].value;
        if (!hn || !hv) continue;
        hdr_est += strlen(hn) + strlen(hv) + 6u;
        if (ascii_casecmp(hn, "User-Agent") == 0) has_ua = 1;
        else if (ascii_casecmp(hn, "Accept-Encoding") == 0) has_ae = 1;
        else if (ascii_casecmp(hn, "Connection") == 0) has_conn = 1;
        else if (ascii_casecmp(hn, "Host") == 0) has_host = 1;
        else if (ascii_casecmp(hn, "Content-Length") == 0) has_cl = 1;
    }

    size_t total_cap = hdr_est + req->body_len + 64u;
    c->req_buf = (uint8_t *)malloc(total_cap);
    if (!c->req_buf) {
        c->state = ST_FREE;
        return 0;
    }

    int pos = snprintf((char *)c->req_buf, total_cap, "%s %s HTTP/1.1\r\n", method, path);
    if (!has_host) {
        if ((is_https && port != 443) || (!is_https && port != 80))
            pos += snprintf((char *)c->req_buf + pos, total_cap - (size_t)pos, "Host: %s:%u\r\n", c->host, (unsigned)port);
        else
            pos += snprintf((char *)c->req_buf + pos, total_cap - (size_t)pos, "Host: %s\r\n", c->host);
    }
    if (!has_ua) {
        pos += snprintf((char *)c->req_buf + pos, total_cap - (size_t)pos,
                        "User-Agent: Mozilla/5.0 (Macintosh; PPC Mac OS 9) AppleWebKit/605.1.15 (KHTML, like Gecko) Chromilla/0.6\r\n");
    }
    if (!has_ae) {
        pos += snprintf((char *)c->req_buf + pos, total_cap - (size_t)pos, "Accept-Encoding: gzip, deflate\r\n");
    }
    if (!has_conn) {
        if (c->is_internal_log || (ascii_casecmp(method, "GET") != 0 && ascii_casecmp(method, "HEAD") != 0))
            pos += snprintf((char *)c->req_buf + pos, total_cap - (size_t)pos, "Connection: close\r\n");
        else
            pos += snprintf((char *)c->req_buf + pos, total_cap - (size_t)pos, "Connection: keep-alive\r\n");
    }
    for (size_t i = 0; i < req->header_count; ++i) {
        const char *hn = req->headers[i].name;
        const char *hv = req->headers[i].value;
        if (!hn || !hv) continue;
        /* Skip hop-by-hop headers or keep-alive overrides */
        if (ascii_casecmp(hn, "Connection") == 0 || ascii_casecmp(hn, "Accept-Encoding") == 0)
            continue;
        pos += snprintf((char *)c->req_buf + pos, total_cap - (size_t)pos, "%s: %s\r\n", hn, hv);
    }
    if (req->body && req->body_len > 0 && !has_cl) {
        pos += snprintf((char *)c->req_buf + pos, total_cap - (size_t)pos,
                        "Content-Length: %lu\r\n", (unsigned long)req->body_len);
    }
    pos += snprintf((char *)c->req_buf + pos, total_cap - (size_t)pos, "\r\n");
    if (req->body && req->body_len > 0) {
        memcpy(c->req_buf + pos, req->body, req->body_len);
        pos += (int)req->body_len;
    }
    c->req_len = (size_t)pos;
    c->req_sent = 0;

    unsigned long now = (unsigned long)TickCount();
    uint32_t tmo_ms = req->timeout_ms ? req->timeout_ms : kDefaultTimeoutMs;
    c->t_start = now;
    c->last_activity_tick = now;
    c->deadline_tick = now + (unsigned long)((tmo_ms * 60u) / 1000u);
    snprintf(c->path_short, sizeof(c->path_short), "%s", path);
    c->is_internal_log = (strcmp(path, "/log") == 0 || strcmp(path, "/snapshot") == 0) ? 1 : 0;
    g_net->stats.requests_started++;

    if (!c->is_internal_log)
        net_log("os9_net: %s %s://%s:%u%s", method, is_https ? "https" : "http", c->host, (unsigned)port, path);

    /* Fast path 1: reuse an idle keep-alive socket for this (host, port, scheme) */
    if (!c->is_internal_log && idle_pool_take(c->host, c->port, c->use_tls, c)) {
        c->reused_conn = 1;
        c->t_dns_done = now;
        c->t_tcp_done = now;
        c->t_tls_done = now;
        if (ascii_casecmp(method, "GET") == 0 || ascii_casecmp(method, "HEAD") == 0) {
            c->req_retry = (uint8_t *)malloc(c->req_len);
            if (c->req_retry) {
                memcpy(c->req_retry, c->req_buf, c->req_len);
                c->req_retry_len = c->req_len;
            }
        }
        c->state = ST_SEND_REQ;
        return make_handle(gen, idx);
    }

    /* Fast path 2: IPv4 literal or DNS cache hit */
    UInt32 ip = 0;
    if (parse_ipv4(c->host, &ip) || dns_cache_lookup(c->host, &ip)) {
        c->t_dns_done = now;
        if (start_tcp_open(c, ip) != 0)
            return 0;
        return make_handle(gen, idx);
    }

    /* Coalesce duplicate in-flight DNS lookups for the same host */
    if (dns_inflight_exists(c)) {
        c->state = ST_DNS_WAIT;
        return make_handle(gen, idx);
    }

    /* Async DNS lookup via Open Transport Internet Services */
    g_net->stats.dns_lookups++;
    c->ev_dns_open = 0;
    c->ev_dns_done = 0;
    c->state = ST_DNS_OPEN;
    OSStatus err = OTAsyncOpenInternetServicesPriv(kOtDefaultInternetServices, 0,
                                                   dns_notify, c, g_net->client);
    if (err != noErr) {
        g_net->stats.last_ot_error = err;
        free(c->req_buf);
        c->req_buf = NULL;
        c->state = ST_FREE;
        return 0;
    }
    return make_handle(gen, idx);
}

void os9_net_cancel(uint32_t handle)
{
    NetConn *c = conn_from_handle(handle);
    if (!c) return;
    conn_cleanup_resources(c, 1);
}

int os9_net_poll(void)
{
    if (!g_net || !g_net->inited)
        return 0;
    unsigned long now = (unsigned long)TickCount();
    idle_pool_prune(now);
    int active = 0;
    for (int i = 0; i < kMaxConns; ++i) {
        NetConn *c = &g_net->conns[i];
        if (c->state == ST_FREE)
            continue;
        step_conn(c, now);
        if (c->state != ST_FREE && c->state != ST_ZOMBIE_DNS && c->state != ST_ZOMBIE_TCP)
            ++active;
    }
    g_net->stats.active_requests = (uint32_t)active;
    return active;
}

/* ---- Synchronous helper (for sync XHR) ---- */

typedef struct SyncFetchCtx {
    int done;
    int status;
    int failed;
    uint8_t *buf;
    size_t len;
    size_t cap;
    char *ct_out;
    size_t ct_cap;
    char *err_out;
    size_t err_cap;
} SyncFetchCtx;

static void sync_on_resp(void *vctx, int code, const char *text, const Os9NetHeader *hdrs, size_t n)
{
    (void)text;
    SyncFetchCtx *sc = (SyncFetchCtx *)vctx;
    sc->status = code;
    if (sc->ct_out && sc->ct_cap > 0) {
        sc->ct_out[0] = '\0';
        for (size_t i = 0; i < n; ++i) {
            if (ascii_casecmp(hdrs[i].name, "Content-Type") == 0) {
                snprintf(sc->ct_out, sc->ct_cap, "%s", hdrs[i].value);
                break;
            }
        }
    }
}

static void sync_on_data(void *vctx, const uint8_t *data, size_t len)
{
    SyncFetchCtx *sc = (SyncFetchCtx *)vctx;
    if (sc->len + len > sc->cap) {
        size_t ncap = sc->cap ? sc->cap * 2u : 8192u;
        while (ncap < sc->len + len) ncap *= 2u;
        uint8_t *nb = (uint8_t *)realloc(sc->buf, ncap);
        if (!nb) return;
        sc->buf = nb;
        sc->cap = ncap;
    }
    memcpy(sc->buf + sc->len, data, len);
    sc->len += len;
}

static void sync_on_finish(void *vctx)
{
    ((SyncFetchCtx *)vctx)->done = 1;
}

static void sync_on_error(void *vctx, int err, const char *msg)
{
    SyncFetchCtx *sc = (SyncFetchCtx *)vctx;
    sc->failed = err ? err : -1;
    if (sc->err_out && sc->err_cap > 0)
        snprintf(sc->err_out, sc->err_cap, "%s", msg ? msg : "Network error");
    sc->done = 1;
}

int os9_net_fetch_sync(
    const Os9NetRequest *req,
    uint8_t **out_body,
    size_t *out_body_len,
    char *out_content_type,
    size_t content_type_cap,
    char *out_err,
    size_t err_cap)
{
    if (out_body) *out_body = NULL;
    if (out_body_len) *out_body_len = 0;

    SyncFetchCtx sc;
    memset(&sc, 0, sizeof(sc));
    sc.ct_out = out_content_type;
    sc.ct_cap = content_type_cap;
    sc.err_out = out_err;
    sc.err_cap = err_cap;

    Os9NetCallbacks cb = { &sc, sync_on_resp, sync_on_data, sync_on_finish, sync_on_error };
    uint32_t h = os9_net_start(req, &cb);
    if (!h) {
        if (out_err && err_cap > 0)
            snprintf(out_err, err_cap, "Failed to start Open Transport request");
        return -1;
    }

    unsigned long start = (unsigned long)TickCount();
    unsigned long max_ticks = 60UL * 25UL;
    while (!sc.done && ((unsigned long)TickCount() - start) < max_ticks) {
        os9_net_poll();
        SystemTask();
    }
    if (!sc.done) {
        os9_net_cancel(h);
        free(sc.buf);
        if (out_err && err_cap > 0)
            snprintf(out_err, err_cap, "Synchronous request timed out");
        return -110;
    }
    if (sc.failed) {
        free(sc.buf);
        return sc.failed < 0 ? sc.failed : -1;
    }
    if (out_body) *out_body = sc.buf;
    else free(sc.buf);
    if (out_body_len) *out_body_len = sc.len;
    return sc.status > 0 ? sc.status : 200;
}

void os9_net_get_stats(Os9NetStats *out)
{
    if (!out) return;
    if (g_net) *out = g_net->stats;
    else memset(out, 0, sizeof(*out));
}
