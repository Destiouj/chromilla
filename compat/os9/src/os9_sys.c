/* Classic Mac OS 9 sysconf, getentropy, and TempMem query helpers. */
#include <os9_compat.h>

#include <Multiverse.h>

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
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

/* Mbed TLS 3.6 PSA external RNG hook (MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG) so
 * psa_crypto_init() succeeds and enables TLS 1.3 on Classic Mac OS 9. */
int32_t mbedtls_psa_external_get_random(void *context, uint8_t *output,
                                        size_t output_size, size_t *output_length)
{
    (void)context;
    if (!output || !output_length)
        return -135; /* PSA_ERROR_INVALID_ARGUMENT */
    size_t done = 0;
    while (done < output_size) {
        size_t chunk = output_size - done;
        if (chunk > 256)
            chunk = 256;
        if (getentropy(output + done, chunk) != 0) {
            *output_length = done;
            return -148; /* PSA_ERROR_INSUFFICIENT_ENTROPY */
        }
        done += chunk;
    }
    *output_length = done;
    return 0; /* PSA_SUCCESS */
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

/* Minimal POSIX filesystem / rusage shims needed by libstdc++ std::filesystem
 * (fs_ops.o) and WebKit WTF (CPUTimePOSIX / FileSystemPOSIX) on Mac OS 9. */

int getrusage(int who, struct rusage *usage)
{
    (void)who;
    if (!usage) {
        errno = EFAULT;
        return -1;
    }
    memset(usage, 0, sizeof(*usage));
    return 0;
}

int fsync(int fd)
{
    (void)fd;
    return 0;
}

int ftruncate(int fd, off_t length)
{
    (void)fd;
    (void)length;
    errno = ENOSYS;
    return -1;
}

int truncate(const char *path, off_t length)
{
    (void)path;
    (void)length;
    errno = ENOSYS;
    return -1;
}

int chdir(const char *path)
{
    (void)path;
    errno = ENOSYS;
    return -1;
}

char *getcwd(char *buf, size_t size)
{
    if (!buf) {
        size_t n = size > 2 ? size : 2;
        buf = (char *)malloc(n);
        if (!buf) {
            errno = ENOMEM;
            return NULL;
        }
        buf[0] = ':';
        buf[1] = '\0';
        return buf;
    }
    if (size < 2) {
        errno = ERANGE;
        return NULL;
    }
    buf[0] = ':';
    buf[1] = '\0';
    return buf;
}

int mkdir(const char *path, mode_t mode)
{
    (void)path;
    (void)mode;
    errno = ENOSYS;
    return -1;
}

int symlink(const char *target, const char *linkpath)
{
    (void)target;
    (void)linkpath;
    errno = ENOSYS;
    return -1;
}

ssize_t readlink(const char *path, char *buf, size_t bufsiz)
{
    (void)path;
    (void)buf;
    (void)bufsiz;
    errno = ENOSYS;
    return -1;
}

int fchmod(int fd, mode_t mode)
{
    (void)fd;
    (void)mode;
    return 0;
}

int fchmodat(int dirfd, const char *pathname, mode_t mode, int flags)
{
    (void)dirfd;
    (void)pathname;
    (void)mode;
    (void)flags;
    return 0;
}

long pathconf(const char *path, int name)
{
    (void)path;
    (void)name;
    errno = ENOSYS;
    return -1L;
}

int dup(int oldfd)
{
    (void)oldfd;
    errno = ENOSYS;
    return -1;
}

int access(const char *pathname, int mode)
{
    (void)mode;
    if (!pathname) {
        errno = EFAULT;
        return -1;
    }
    struct stat st;
    if (stat(pathname, &st) != 0) {
        return -1;
    }
    return 0;
}

int rmdir(const char *pathname)
{
    (void)pathname;
    errno = ENOSYS;
    return -1;
}
