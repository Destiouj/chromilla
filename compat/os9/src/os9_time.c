/* Classic Mac OS 9 clock_gettime, nanosleep, and usleep backed by
 * Microseconds(), ReadDateTime(), and ReadLocation(). */
#include <os9_compat.h>

#include <Multiverse.h>

#include <errno.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>

/* Microseconds and ReadLocation are in InterfaceLib; Multiversal headers omit them. */
typedef struct {
    uint32_t hi, lo;
} Os9Wide;
extern pascal void Microseconds(Os9Wide *us);

typedef struct {
    int32_t latitude, longitude;
    int32_t gmt_delta;
} Os9Location;
extern pascal void ReadLocation(Os9Location *loc);

/* Seconds between Mac epoch (1904-01-01) and Unix epoch (1970-01-01). */
#define MAC_TO_UNIX_EPOCH 2082844800LL

static uint64_t os9_microseconds(void)
{
    Os9Wide us;
    Microseconds(&us);
    return ((uint64_t)us.hi << 32) | (uint64_t)us.lo;
}

static int32_t os9_gmt_offset(void)
{
    Os9Location loc;
    loc.latitude = 0;
    loc.longitude = 0;
    loc.gmt_delta = 0;
    ReadLocation(&loc);
    int32_t d = (int32_t)((uint32_t)loc.gmt_delta & 0x00FFFFFFu);
    if (d & 0x00800000) {
        d -= 0x01000000;
    }
    return d;
}

int clock_gettime(clockid_t clk_id, struct timespec *tp)
{
    if (!tp) {
        errno = EFAULT;
        return -1;
    }
    if (clk_id == CLOCK_MONOTONIC) {
        uint64_t us = os9_microseconds();
        tp->tv_sec = (time_t)(us / 1000000ULL);
        tp->tv_nsec = (long)((us % 1000000ULL) * 1000ULL);
        return 0;
    }
    if (clk_id == CLOCK_REALTIME) {
        unsigned long mac_secs = 0;
        ReadDateTime(&mac_secs);
        int64_t unix_secs = (int64_t)mac_secs - (int64_t)os9_gmt_offset() - MAC_TO_UNIX_EPOCH;
        if (unix_secs < 0) unix_secs = 0;
        uint64_t us = os9_microseconds();
        tp->tv_sec = (time_t)unix_secs;
        tp->tv_nsec = (long)((us % 1000000ULL) * 1000ULL);
        return 0;
    }
    errno = EINVAL;
    return -1;
}

int nanosleep(const struct timespec *req, struct timespec *rem)
{
    (void)rem;
    if (!req || req->tv_sec < 0 || req->tv_nsec < 0 || req->tv_nsec >= 1000000000L) {
        errno = EINVAL;
        return -1;
    }
    uint64_t wait_us = (uint64_t)req->tv_sec * 1000000ULL + (uint64_t)(req->tv_nsec / 1000L);
    uint64_t start = os9_microseconds();
    while (os9_microseconds() - start < wait_us) {
        os9_thread_yield();
    }
    return 0;
}

int usleep(useconds_t usec)
{
    struct timespec ts;
    ts.tv_sec = (time_t)(usec / 1000000u);
    ts.tv_nsec = (long)((usec % 1000000u) * 1000u);
    return nanosleep(&ts, NULL);
}
