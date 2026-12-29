/* Classic Mac OS 9 compatibility helpers for WebKit WTF / JSC. */
#ifndef CHROMILLA_OS9_COMPAT_H_
#define CHROMILLA_OS9_COMPAT_H_

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Stack bounds for the current thread (needed by JavaScriptCore's conservative
 * GC StackBounds on Mac OS 9 cooperative threads and the main application
 * thread). |origin| is the high address (top of stack), |end| is the low
 * address (stack grows downward on PowerPC). */
void os9_thread_stack_bounds(void **origin, void **end);

/* Re-reads StackSpace() for the main thread after SetApplLimit()/MaxApplZone(). */
void os9_refresh_main_stack_bounds(void);

/* Optional hook invoked by WebKit WTFCrash() on Mac OS 9 so probes can log
 * and serve assertion failures over HTTP instead of triggering a Type 2 bomb. */
void os9_wtf_set_crash_handler(void (*handler)(const char *msg));
void os9_wtf_report_crash(const char *msg);

/* Returns 1 when called on the main application thread, 0 on a worker thread. */
int os9_is_main_thread(void);

/* Cooperative yield helper: yields to ready Thread Manager threads without
 * starving the Mac OS 9 event loop. */
void os9_thread_yield(void);

/* Entropy fill (mixes Microseconds, TickCount, and state; Stage 3 upgrades
 * this to Milla's full entropy pool). */
int getentropy(void *buf, size_t buflen);

int clock_gettime(clockid_t clk_id, struct timespec *tp);
int nanosleep(const struct timespec *req, struct timespec *rem);

/* Classic Mac OS 9 TempMem diagnostics. */
size_t os9_free_temp_mem(void);

/* Power-of-two aligned allocator backed by Mac OS 9 TempMem (fallback NewPtr),
 * used by WTF fastAlignedMalloc / fastAlignedFree for JSC 16 KB MarkedBlocks. */
void *os9_aligned_alloc(size_t alignment, size_t size);
void os9_aligned_free(void *ptr);

#ifndef CLOCK_REALTIME
#define CLOCK_REALTIME 1
#endif
#ifndef CLOCK_MONOTONIC
#define CLOCK_MONOTONIC 4
#endif
#ifndef CLOCK_PROCESS_CPUTIME_ID
#define CLOCK_PROCESS_CPUTIME_ID CLOCK_MONOTONIC
#endif
#ifndef CLOCK_THREAD_CPUTIME_ID
#define CLOCK_THREAD_CPUTIME_ID CLOCK_MONOTONIC
#endif

#ifndef _SC_PAGESIZE
#define _SC_PAGESIZE 8
#endif
#ifndef _SC_PAGE_SIZE
#define _SC_PAGE_SIZE _SC_PAGESIZE
#endif
#ifndef _SC_NPROCESSORS_ONLN
#define _SC_NPROCESSORS_ONLN 9
#endif

#ifdef __cplusplus
}
#endif

#endif /* CHROMILLA_OS9_COMPAT_H_ */
