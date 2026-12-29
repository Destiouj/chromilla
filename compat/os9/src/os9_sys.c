/* Classic Mac OS 9 sysconf, getentropy, and TempMem query helpers. */
#include <os9_compat.h>

#include <Multiverse.h>

#include <errno.h>
#include <stdint.h>
#include <unistd.h>

typedef struct {
    uint32_t hi, lo;
} Os9SysWide;
extern pascal void Microseconds(Os9SysWide *us);

static uint64_t g_entropy_state = 0x9e3779b97f4a7c15ULL;

static uint64_t splitmix64_next(void)
{
    Os9SysWide us;
    Microseconds(&us);
    uint64_t mix = ((uint64_t)us.hi << 32) | (uint64_t)us.lo;
    mix ^= (uint64_t)TickCount() * 0xbf58476d1ce4e5b9ULL;
    g_entropy_state += 0x9e3779b97f4a7c15ULL ^ mix;
    uint64_t z = g_entropy_state;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

int getentropy(void *buf, size_t buflen)
{
    if (!buf || buflen > 256) {
        errno = EIO;
        return -1;
    }
    uint8_t *out = (uint8_t *)buf;
    size_t i = 0;
    while (i < buflen) {
        uint64_t v = splitmix64_next();
        for (int b = 0; b < 8 && i < buflen; ++b, ++i) {
            out[i] = (uint8_t)(v >> (b * 8));
        }
    }
    return 0;
}

long sysconf(int name)
{
    switch (name) {
        case _SC_PAGESIZE:
            return 4096L;
        case _SC_NPROCESSORS_ONLN:
            return 1L;
        default:
            errno = EINVAL;
            return -1L;
    }
}

size_t os9_free_temp_mem(void)
{
    return (size_t)TempFreeMem();
}
