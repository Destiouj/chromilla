/* Minimal non-blocking Open Transport HTTP/1.0 server for Mac OS 9 probes.
 * Uses the same TN1173 Priv client-record pattern proven in Milla's net_ot.c. */
#include <os9_http_log.h>
#include <os9_ot_client.h>

#include <Multiverse.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Open Transport declarations (from Inside Macintosh & Milla ot.h) ---- */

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

typedef struct Os9OtBind {
    Os9OtNetbuf addr;
    UInt32 qlen;
} Os9OtBind;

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

typedef struct Os9OtInterfaceInfo {
    UInt32 fAddress;
    UInt32 fNetmask;
    UInt32 fBroadcastAddr;
    UInt32 fDefaultGatewayAddr;
    UInt32 fDNSAddr;
    UInt16 fVersion;
    UInt16 fHWAddrLen;
    UInt8 fRest[256];
} Os9OtInterfaceInfo;

enum {
    kOtInitApplication = 3,
    kOtAfInet = 2,
    kOtDefaultInterface = -1,
    kOtEvListen = 0x0001,
    kOtEvData = 0x0004,
    kOtEvDisconnect = 0x0010,
    kOtEvOrdRel = 0x0080,
    kOtEvGoData = 0x0100,
    kOtLookErr = -3158,
    kOtFlowErr = -3161,
    kOtNoDataErr = -3162
};

#define kOtEvBindComplete   ((Os9OtEvent)0x20000001UL)
#define kOtEvAcceptComplete ((Os9OtEvent)0x20000003UL) /* T_ACCEPTCOMPLETE = kCOMPLETEEVENT | 3 */
#define kOtEvOpenComplete   ((Os9OtEvent)0x20000007UL)

extern pascal Os9OtConfig *OTCreateConfiguration(const char *path);
extern pascal OSStatus OTAsyncOpenEndpointPriv(Os9OtConfig *cfg, UInt32 oflag, void *info,
                                               Os9OtNotifyProc proc, void *ctx,
                                               Os9OtClient *client);
extern pascal OSStatus OTCloseProviderPriv(Os9OtRef ref, Os9OtClient *client);
extern pascal OSStatus OTSetNonBlocking(Os9OtRef ref);
extern pascal OSStatus OTBind(Os9OtRef ep, Os9OtBind *req, Os9OtBind *ret);
extern pascal OSStatus OTListen(Os9OtRef ep, Os9OtCall *call);
extern pascal OSStatus OTAccept(Os9OtRef listener, Os9OtRef worker, Os9OtCall *call);
extern pascal OSStatus OTRcvDisconnect(Os9OtRef ep, void *discon);
extern pascal OSStatus OTRcvOrderlyDisconnect(Os9OtRef ep);
extern pascal OSStatus OTSndOrderlyDisconnect(Os9OtRef ep);
extern pascal Os9OtResult OTLook(Os9OtRef ep);
extern pascal Os9OtResult OTSnd(Os9OtRef ep, void *buf, UInt32 n, UInt32 flags);
extern pascal Os9OtResult OTRcv(Os9OtRef ep, void *buf, UInt32 n, UInt32 *flags);
extern pascal OSStatus OTInetGetInterfaceInfo(Os9OtInterfaceInfo *info, SInt32 index);
extern pascal OSErr HoldMemory(void *address, unsigned long count);
extern pascal OSErr UnholdMemory(void *address, unsigned long count);

/* ---- Server state ---- */

#define LOG_BUF_CAP  65536u
#define RESP_BUF_CAP 70000u
#define REQ_BUF_CAP  1024u

typedef enum {
    L_OPENING = 0,
    L_BINDING,
    L_READY,
    L_FAILED
} ListenerState;

typedef enum {
    C_IDLE = 0,
    C_OPENING_WORKER,
    C_ACCEPTING,
    C_READING,
    C_WRITING,
    C_CLOSING
} ConnState;

struct Os9HttpLogServer {
    Os9OtClient *client;
    int ot_inited;
    int held;

    uint16_t port;
    UInt32 local_ip;
    int stage;
    int passed;
    int failed;
    int done;
    int quit_requested;

    /* Listener */
    Os9OtRef listener;
    ListenerState lstate;
    volatile uint8_t l_ev_open, l_ev_bind, l_ev_listen;
    volatile Os9OtResult l_open_res, l_bind_res;
    void *volatile l_open_ref;
    Os9OtInetAddress bind_addr;
    Os9OtBind bind_req;

    /* Single active worker connection (re-created per request) */
    Os9OtRef worker;
    ConnState cstate;
    volatile uint8_t w_ev_open, w_ev_accept, w_ev_disc;
    volatile Os9OtResult w_open_res, w_accept_res;
    void *volatile w_open_ref;
    Os9OtInetAddress peer_addr;
    Os9OtCall pending_call;

    char req[REQ_BUF_CAP];
    size_t req_len;
    unsigned long conn_start_ticks;

    char log_buf[LOG_BUF_CAP];
    size_t log_len;

    char resp_buf[RESP_BUF_CAP];
    size_t resp_len;
    size_t resp_sent;
};

static void ot_barrier(void)
{
#if defined(__powerpc__) || defined(__ppc__)
    __asm__ __volatile__("sync" ::: "memory");
#else
    __asm__ __volatile__("" ::: "memory");
#endif
}

static pascal void listener_notify(void *ctx, Os9OtEvent code, Os9OtResult result, void *cookie)
{
    Os9HttpLogServer *s = (Os9HttpLogServer *)ctx;
    if (code == kOtEvOpenComplete) {
        s->l_open_ref = cookie;
        s->l_open_res = result;
        ot_barrier();
        s->l_ev_open = 1;
    } else if (code == kOtEvBindComplete) {
        s->l_bind_res = result;
        ot_barrier();
        s->l_ev_bind = 1;
    } else if (code == kOtEvListen) {
        ot_barrier();
        s->l_ev_listen = 1;
    } else if (code == kOtEvAcceptComplete) {
        s->w_accept_res = result;
        ot_barrier();
        s->w_ev_accept = 1;
    }
}

static pascal void worker_notify(void *ctx, Os9OtEvent code, Os9OtResult result, void *cookie)
{
    Os9HttpLogServer *s = (Os9HttpLogServer *)ctx;
    if (code == kOtEvOpenComplete) {
        s->w_open_ref = cookie;
        s->w_open_res = result;
        ot_barrier();
        s->w_ev_open = 1;
    } else if (code == kOtEvDisconnect || code == kOtEvOrdRel) {
        ot_barrier();
        s->w_ev_disc = 1;
    }
}

static void close_worker(Os9HttpLogServer *s)
{
    if (s->worker) {
        if (s->cstate != C_CLOSING) {
            OTSndOrderlyDisconnect(s->worker);
        }
        OTCloseProviderPriv(s->worker, s->client);
        s->worker = NULL;
    }
    s->cstate = C_IDLE;
    s->req_len = 0;
    s->resp_len = 0;
    s->resp_sent = 0;
    s->w_ev_open = 0;
    s->w_ev_accept = 0;
    s->w_ev_disc = 0;
}

static void build_response(Os9HttpLogServer *s)
{
    int is_head = (strncmp(s->req, "HEAD ", 5) == 0);
    const char *path = s->req;
    const char *sp = strchr(s->req, ' ');
    if (sp) path = sp + 1;

    int want_status = (strncmp(path, "/status", 7) == 0);
    int want_quit = (strncmp(path, "/quit", 5) == 0);
    int want_html = (strncmp(path, "/ ", 2) == 0 || strncmp(path, "/\r", 2) == 0 ||
                     strncmp(path, "/\n", 2) == 0 || strncmp(path, "/index.html", 11) == 0);
    if (want_quit) {
        s->quit_requested = 1;
    }

    if (want_status) {
        char body[256];
        int blen = snprintf(body, sizeof(body),
                            "{\"stage\":%d,\"passed\":%d,\"failed\":%d,\"done\":%s,\"log_bytes\":%lu}\n",
                            s->stage, s->passed, s->failed, s->done ? "true" : "false",
                            (unsigned long)s->log_len);
        if (blen < 0) blen = 0;
        if ((size_t)blen >= sizeof(body)) blen = (int)sizeof(body) - 1;
        int n = snprintf(s->resp_buf, sizeof(s->resp_buf),
                         "HTTP/1.0 200 OK\r\n"
                         "Content-Type: application/json\r\n"
                         "Access-Control-Allow-Origin: *\r\n"
                         "Cache-Control: no-store\r\n"
                         "Content-Length: %d\r\n"
                         "Connection: close\r\n\r\n%s",
                         blen, is_head ? "" : body);
        s->resp_len = (n > 0 && (size_t)n < sizeof(s->resp_buf)) ? (size_t)n : (n > 0 ? sizeof(s->resp_buf) - 1 : 0);
    } else if (want_quit) {
        const char *body = "ChromillaProbe quitting.\n";
        int n = snprintf(s->resp_buf, sizeof(s->resp_buf),
                         "HTTP/1.0 200 OK\r\n"
                         "Content-Type: text/plain; charset=utf-8\r\n"
                         "Access-Control-Allow-Origin: *\r\n"
                         "Cache-Control: no-store\r\n"
                         "Content-Length: %lu\r\n"
                         "Connection: close\r\n\r\n%s",
                         (unsigned long)strlen(body), is_head ? "" : body);
        s->resp_len = (n > 0 && (size_t)n < sizeof(s->resp_buf)) ? (size_t)n : (n > 0 ? sizeof(s->resp_buf) - 1 : 0);
    } else if (want_html) {
        static const char kHead[] =
            "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
            "<title>Chromilla Probe Log</title>";
        static const char kTail[] = "</pre></body></html>\n";
        char mid[320];
        int mlen = snprintf(mid, sizeof(mid),
                            "%s</head><body style=\"font-family:monospace;padding:12px;\">"
                            "<h3>Chromilla Stage %d &mdash; %d passed, %d failed (%s)</h3>"
                            "<p><a href=\"/log\">/log</a> | <a href=\"/status\">/status</a> | <a href=\"/quit\">/quit</a></p><pre>",
                            s->done ? "" : "<meta http-equiv=\"refresh\" content=\"3\">",
                            s->stage, s->passed, s->failed, s->done ? "done" : "running");
        if (mlen < 0) mlen = 0;
        if ((size_t)mlen >= sizeof(mid)) mlen = (int)sizeof(mid) - 1;
        size_t head_len = sizeof(kHead) - 1;
        size_t tail_len = sizeof(kTail) - 1;
        size_t max_body = sizeof(s->resp_buf) - 512u;
        size_t max_log = (max_body > head_len + (size_t)mlen + tail_len)
                             ? (max_body - head_len - (size_t)mlen - tail_len)
                             : 0u;
        size_t copy = s->log_len < max_log ? s->log_len : max_log;
        size_t body_len = head_len + (size_t)mlen + copy + tail_len;
        int hdr = snprintf(s->resp_buf, sizeof(s->resp_buf),
                           "HTTP/1.0 200 OK\r\n"
                           "Content-Type: text/html; charset=utf-8\r\n"
                           "Access-Control-Allow-Origin: *\r\n"
                           "Cache-Control: no-store\r\n"
                           "Content-Length: %lu\r\n"
                           "Connection: close\r\n\r\n",
                           (unsigned long)body_len);
        if (hdr < 0) hdr = 0;
        if (is_head) {
            s->resp_len = (size_t)hdr;
        } else {
            size_t pos = (size_t)hdr;
            memcpy(s->resp_buf + pos, kHead, head_len); pos += head_len;
            memcpy(s->resp_buf + pos, mid, (size_t)mlen); pos += (size_t)mlen;
            if (copy) {
                memcpy(s->resp_buf + pos, s->log_buf, copy);
                pos += copy;
            }
            memcpy(s->resp_buf + pos, kTail, tail_len); pos += tail_len;
            s->resp_len = pos;
        }
    } else {
        int hdr = snprintf(s->resp_buf, sizeof(s->resp_buf),
                           "HTTP/1.0 200 OK\r\n"
                           "Content-Type: text/plain; charset=utf-8\r\n"
                           "Access-Control-Allow-Origin: *\r\n"
                           "Cache-Control: no-store\r\n"
                           "Content-Length: %lu\r\n"
                           "Connection: close\r\n\r\n",
                           (unsigned long)s->log_len);
        if (hdr < 0) hdr = 0;
        if (is_head) {
            s->resp_len = (size_t)hdr;
        } else {
            size_t copy = s->log_len;
            if ((size_t)hdr + copy > sizeof(s->resp_buf)) {
                copy = sizeof(s->resp_buf) - (size_t)hdr;
            }
            memcpy(s->resp_buf + hdr, s->log_buf, copy);
            s->resp_len = (size_t)hdr + copy;
        }
    }
    s->resp_sent = 0;
}

Os9HttpLogServer *os9_http_log_start(uint16_t port)
{
    Os9HttpLogServer *s = (Os9HttpLogServer *)calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->port = port;

    /* Acquire shared process-wide TN1173 Open Transport client record. */
    s->client = os9_ot_client_acquire();
    if (!s->client) {
        free(s);
        return NULL;
    }
    if (HoldMemory(s, sizeof(*s)) == noErr) {
        s->held = 1;
    }
    s->ot_inited = 1;

    Os9OtInterfaceInfo ifinfo;
    memset(&ifinfo, 0, sizeof(ifinfo));
    if (OTInetGetInterfaceInfo(&ifinfo, kOtDefaultInterface) == noErr) {
        s->local_ip = ifinfo.fAddress;
    }

    Os9OtConfig *cfg = OTCreateConfiguration("tilisten,tcp");
    if (!cfg) {
        s->lstate = L_FAILED;
        return s;
    }
    s->lstate = L_OPENING;
    OSStatus err = OTAsyncOpenEndpointPriv(cfg, 0, NULL, listener_notify, s, s->client);
    if (err != noErr) {
        s->lstate = L_FAILED;
    }
    return s;
}

void os9_http_log_append(Os9HttpLogServer *s, const char *line)
{
    if (!s || !line) return;
    size_t len = strlen(line);
    if (s->log_len + len + 1 >= LOG_BUF_CAP) {
        if (LOG_BUF_CAP <= s->log_len + 2) return;
        len = LOG_BUF_CAP - s->log_len - 2;
    }
    memcpy(s->log_buf + s->log_len, line, len);
    s->log_len += len;
    s->log_buf[s->log_len++] = '\n';
    s->log_buf[s->log_len] = '\0';
}

void os9_http_log_set_status(Os9HttpLogServer *s, int stage, int passed, int failed, int done)
{
    if (!s) return;
    s->stage = stage;
    s->passed = passed;
    s->failed = failed;
    s->done = done;
}

void os9_http_log_poll(Os9HttpLogServer *s)
{
    if (!s || !s->ot_inited) return;

    /* 1. Drive listener state machine */
    if (s->lstate == L_OPENING && s->l_ev_open) {
        s->l_ev_open = 0;
        ot_barrier();
        if (s->l_open_res != noErr || !s->l_open_ref) {
            s->lstate = L_FAILED;
            return;
        }
        s->listener = s->l_open_ref;
        OTSetNonBlocking(s->listener);

        memset(&s->bind_addr, 0, sizeof(s->bind_addr));
        s->bind_addr.fAddressType = kOtAfInet;
        s->bind_addr.fPort = s->port;
        s->bind_addr.fHost = 0; /* INADDR_ANY */

        memset(&s->bind_req, 0, sizeof(s->bind_req));
        s->bind_req.addr.buf = (UInt8 *)&s->bind_addr;
        s->bind_req.addr.len = sizeof(s->bind_addr);
        s->bind_req.addr.maxlen = sizeof(s->bind_addr);
        s->bind_req.qlen = 4;

        s->lstate = L_BINDING;
        if (OTBind(s->listener, &s->bind_req, NULL) != noErr) {
            s->lstate = L_FAILED;
        }
        return;
    }

    if (s->lstate == L_BINDING && s->l_ev_bind) {
        s->l_ev_bind = 0;
        ot_barrier();
        s->lstate = (s->l_bind_res == noErr) ? L_READY : L_FAILED;
        return;
    }

    if (s->lstate != L_READY) {
        return;
    }

    /* 2. Accept incoming connection when idle */
    if (s->cstate == C_IDLE) {
        memset(&s->pending_call, 0, sizeof(s->pending_call));
        s->pending_call.addr.buf = (UInt8 *)&s->peer_addr;
        s->pending_call.addr.maxlen = sizeof(s->peer_addr);
        OSStatus lerr = OTListen(s->listener, &s->pending_call);
        if (lerr == noErr) {
            s->l_ev_listen = 0;
            Os9OtConfig *wcfg = OTCreateConfiguration("tcp");
            if (wcfg &&
                OTAsyncOpenEndpointPriv(wcfg, 0, NULL, worker_notify, s, s->client) == noErr) {
                s->cstate = C_OPENING_WORKER;
                s->conn_start_ticks = (unsigned long)TickCount();
            }
        }
        return;
    }

    /* 3. Worker opened -> OTAccept */
    if (s->cstate == C_OPENING_WORKER && s->w_ev_open) {
        s->w_ev_open = 0;
        ot_barrier();
        if (s->w_open_res != noErr || !s->w_open_ref) {
            close_worker(s);
            return;
        }
        s->worker = s->w_open_ref;
        OTSetNonBlocking(s->worker);
        s->cstate = C_ACCEPTING;
        OSStatus aerr = OTAccept(s->listener, s->worker, &s->pending_call);
        if (aerr != noErr) {
            close_worker(s);
        }
        return;
    }

    /* 4. OTAccept completed -> read HTTP request line */
    if (s->cstate == C_ACCEPTING && s->w_ev_accept) {
        s->w_ev_accept = 0;
        ot_barrier();
        if (s->w_accept_res != noErr) {
            close_worker(s);
            return;
        }
        s->req_len = 0;
        s->req[0] = '\0';
        s->cstate = C_READING;
        s->conn_start_ticks = (unsigned long)TickCount();
        return;
    }

    /* 5. Read HTTP request */
    if (s->cstate == C_READING) {
        UInt32 flags = 0;
        if (s->req_len + 1 < REQ_BUF_CAP) {
            Os9OtResult n = OTRcv(s->worker, s->req + s->req_len,
                                  (UInt32)(REQ_BUF_CAP - 1 - s->req_len), &flags);
            if (n > 0) {
                s->req_len += (size_t)n;
                s->req[s->req_len] = '\0';
            } else if (n == kOtLookErr) {
                Os9OtResult lk = OTLook(s->worker);
                if (lk == kOtEvDisconnect) {
                    OTRcvDisconnect(s->worker, NULL);
                    close_worker(s);
                    return;
                } else if (lk == kOtEvOrdRel) {
                    OTRcvOrderlyDisconnect(s->worker);
                }
            }
        }
        /* Once we see end-of-line or headers (or after 30 ticks ~0.5s), respond. */
        if (strstr(s->req, "\r\n\r\n") != NULL || strchr(s->req, '\n') != NULL ||
            ((unsigned long)TickCount() - s->conn_start_ticks) > 30u) {
            build_response(s);
            s->cstate = C_WRITING;
        }
        return;
    }

    /* 6. Write HTTP response */
    if (s->cstate == C_WRITING) {
        while (s->resp_sent < s->resp_len) {
            UInt32 chunk = (UInt32)(s->resp_len - s->resp_sent);
            if (chunk > 8192u) chunk = 8192u;
            Os9OtResult sent = OTSnd(s->worker, s->resp_buf + s->resp_sent, chunk, 0);
            if (sent > 0) {
                s->resp_sent += (size_t)sent;
            } else if (sent == kOtFlowErr) {
                return; /* try again next poll */
            } else {
                close_worker(s);
                return;
            }
        }
        /* Wait briefly after OTSndOrderlyDisconnect so OT flushes the response
         * packets before OTCloseProviderPriv tears down the TCP stream. */
        OTSndOrderlyDisconnect(s->worker);
        s->conn_start_ticks = (unsigned long)TickCount();
        s->cstate = C_CLOSING;
        return;
    }

    /* 7. Brief graceful drain before closing worker endpoint */
    if (s->cstate == C_CLOSING) {
        if (s->w_ev_disc || ((unsigned long)TickCount() - s->conn_start_ticks) >= 18u) {
            close_worker(s);
        }
        return;
    }

    /* Safety timeout (5 s = 300 ticks) for stuck half-open connections */
    if (((unsigned long)TickCount() - s->conn_start_ticks) > 300u) {
        close_worker(s);
    }
}

int os9_http_log_quit_requested(const Os9HttpLogServer *s)
{
    return s ? s->quit_requested : 0;
}

void os9_http_log_ip(const Os9HttpLogServer *s, char *out, size_t out_size)
{
    if (!out || out_size == 0) return;
    UInt32 ip = s ? s->local_ip : 0;
    snprintf(out, out_size, "%u.%u.%u.%u",
             (unsigned)((ip >> 24) & 0xFFu),
             (unsigned)((ip >> 16) & 0xFFu),
             (unsigned)((ip >> 8) & 0xFFu),
             (unsigned)(ip & 0xFFu));
}

uint16_t os9_http_log_port(const Os9HttpLogServer *s)
{
    return (s && s->lstate == L_READY) ? s->port : 0;
}

int os9_http_log_ready(const Os9HttpLogServer *s)
{
    if (!s) return -1;
    if (s->lstate == L_READY) return 1;
    if (s->lstate == L_FAILED) return -1;
    return 0;
}

void os9_http_log_stop(Os9HttpLogServer *s)
{
    if (!s) return;
    /* Drain any in-flight async endpoint opens before closing OT client. */
    if (s->lstate == L_OPENING || s->cstate == C_OPENING_WORKER) {
        unsigned long t0 = (unsigned long)TickCount();
        while ((s->lstate == L_OPENING || s->cstate == C_OPENING_WORKER) &&
               ((unsigned long)TickCount() - t0) < 30u) {
            if (s->lstate == L_OPENING && s->l_ev_open) {
                s->l_ev_open = 0;
                ot_barrier();
                if (s->l_open_res == noErr && s->l_open_ref)
                    s->listener = s->l_open_ref;
                s->lstate = L_FAILED;
            }
            if (s->cstate == C_OPENING_WORKER && s->w_ev_open) {
                s->w_ev_open = 0;
                ot_barrier();
                if (s->w_open_res == noErr && s->w_open_ref)
                    s->worker = s->w_open_ref;
                s->cstate = C_IDLE;
            }
            SystemTask();
        }
    }
    close_worker(s);
    if (s->listener) {
        OTCloseProviderPriv(s->listener, s->client);
        s->listener = NULL;
    }
    if (s->ot_inited) {
        os9_ot_client_release();
        s->ot_inited = 0;
        s->client = NULL;
    }
    if (s->held) {
        UnholdMemory(s, sizeof(*s));
        s->held = 0;
    }
    free(s);
}
