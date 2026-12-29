/* Minimal Open Transport HTTP server for Mac OS 9 test probes.
 * Serves the live test log on TCP port 8080 so host machines can pull results
 * directly via curl/browser without copying files off the Mac.
 *
 * Endpoints:
 *   GET / or /log  -> text/plain full test log
 *   GET /status    -> application/json {"stage":0,"passed":N,"failed":M,"done":bool}
 *   GET /quit      -> 200 OK and sets quit_requested = 1 */
#ifndef CHROMILLA_OS9_HTTP_LOG_H_
#define CHROMILLA_OS9_HTTP_LOG_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Os9HttpLogServer Os9HttpLogServer;

/* Starts an HTTP server on |port| (e.g., 8080) using Open Transport.
 * Returns NULL if Open Transport / TCP is unavailable. */
Os9HttpLogServer *os9_http_log_start(uint16_t port);

/* Appends a line (with trailing '\n') to the served log buffer. */
void os9_http_log_append(Os9HttpLogServer *srv, const char *line);

/* Updates the JSON /status counters. */
void os9_http_log_set_status(Os9HttpLogServer *srv, int stage, int passed, int failed, int done);

/* Pumps pending Open Transport accept/read/write/close events (call from WaitNextEvent loop). */
void os9_http_log_poll(Os9HttpLogServer *srv);

/* Returns 1 if a client requested GET /quit. */
int os9_http_log_quit_requested(const Os9HttpLogServer *srv);

/* Writes the Mac's local IPv4 string (e.g. "192.168.1.50") or "0.0.0.0" if unknown. */
void os9_http_log_ip(const Os9HttpLogServer *srv, char *out, size_t out_size);

/* Returns the listening port, or 0 if not listening. */
uint16_t os9_http_log_port(const Os9HttpLogServer *srv);

/* Returns 1 once the listener is bound and accepting connections, -1 on error, 0 while opening. */
int os9_http_log_ready(const Os9HttpLogServer *srv);

/* Cleanly shuts down endpoints and closes Open Transport. */
void os9_http_log_stop(Os9HttpLogServer *srv);

#ifdef __cplusplus
}
#endif

#endif /* CHROMILLA_OS9_HTTP_LOG_H_ */
