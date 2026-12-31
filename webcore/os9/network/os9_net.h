/* Non-blocking Classic Mac OS 9 Open Transport + Mbed TLS 3.6 + zlib
 * HTTP/1.1 & HTTPS client for Chromilla (Stage 4).
 *
 * Pure C11 — no WebKit/C++ dependencies. Driven cooperatively from the
 * application's main event loop via os9_net_poll(). */
#ifndef CHROMILLA_OS9_NET_H
#define CHROMILLA_OS9_NET_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Os9NetHeader {
    const char *name;
    const char *value;
} Os9NetHeader;

typedef struct Os9NetRequest {
    const char *method;        /* "GET", "POST", "HEAD", etc. (default "GET") */
    const char *scheme;        /* "http" or "https" */
    const char *host;          /* hostname or IPv4 literal */
    uint16_t port;             /* 0 = default (80 for http, 443 for https) */
    const char *path;          /* "/path?query" (default "/") */
    const Os9NetHeader *headers;
    size_t header_count;
    const uint8_t *body;
    size_t body_len;
    uint32_t timeout_ms;       /* 0 = default (30000 ms) */
} Os9NetRequest;

typedef void (*Os9NetResponseFn)(
    void *ctx,
    int status_code,
    const char *status_text,
    const Os9NetHeader *headers,
    size_t header_count);

typedef void (*Os9NetDataFn)(void *ctx, const uint8_t *data, size_t len);
typedef void (*Os9NetFinishFn)(void *ctx);
typedef void (*Os9NetErrorFn)(void *ctx, int err_code, const char *message);
typedef void (*Os9NetLogFn)(const char *msg);

typedef struct Os9NetCallbacks {
    void *ctx;
    Os9NetResponseFn on_response;
    Os9NetDataFn on_data;
    Os9NetFinishFn on_finish;
    Os9NetErrorFn on_error;
} Os9NetCallbacks;

typedef struct Os9NetStats {
    uint32_t requests_started;
    uint32_t requests_completed;
    uint32_t requests_failed;
    uint32_t active_requests;
    uint32_t dns_cache_hits;
    uint32_t dns_lookups;
    uint32_t tls_cache_hits;
    uint32_t tls_cache_misses;
    uint32_t bytes_sent;
    uint32_t bytes_received;
    long last_ot_error;
    int last_tls_error;
} Os9NetStats;

/* Initialize Open Transport networking stack (idempotent). Returns 0 on success. */
int os9_net_init(void);

/* Shut down Open Transport networking stack and cancel all active requests. */
void os9_net_shutdown(void);

/* Optional diagnostic logger callback. */
void os9_net_set_log_fn(Os9NetLogFn fn);
void os9_net_log_msg(const char *msg);

/* Start a non-blocking HTTP/1.1 or HTTPS request.
 * Returns a non-zero request handle, or 0 on immediate failure. */
uint32_t os9_net_start(const Os9NetRequest *req, const Os9NetCallbacks *cb);

/* Cancel an active request (no further callbacks will fire for it). */
void os9_net_cancel(uint32_t handle);

/* Advance all active DNS lookups, TCP connects, TLS handshakes, and HTTP transfers.
 * Call frequently from the main event loop. Returns number of active requests. */
int os9_net_poll(void);

/* Convenience synchronous fetch (pumps os9_net_poll until this request completes).
 * Caller must free(*out_body) if *out_body != NULL. Returns HTTP status (>0) or <0 on error. */
int os9_net_fetch_sync(
    const Os9NetRequest *req,
    uint8_t **out_body,
    size_t *out_body_len,
    char *out_content_type,
    size_t content_type_cap,
    char *out_err,
    size_t err_cap);

void os9_net_get_stats(Os9NetStats *out);

#ifdef __cplusplus
}
#endif

#endif /* CHROMILLA_OS9_NET_H */
