/* Classic Mac OS 9 platform glue & tiny missing POSIX stubs for WebKit WTF. */
#include <os9_compat.h>
#include <pthread.h>
#include <Multiverse.h>

#include <errno.h>
#include <malloc.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>

extern "C" {

pid_t getpid(void)
{
    return 1;
}

int isatty(int)
{
    return 0;
}

char *getenv(const char *)
{
    return nullptr;
}

unsigned int sleep(unsigned int seconds)
{
    struct timespec ts;
    ts.tv_sec = static_cast<time_t>(seconds);
    ts.tv_nsec = 0;
    nanosleep(&ts, nullptr);
    return 0;
}

int posix_memalign(void **memptr, size_t alignment, size_t size)
{
    if (!memptr || alignment < sizeof(void *) || (alignment & (alignment - 1)) != 0)
        return EINVAL;
    void *p = memalign(alignment, size ? size : 1);
    if (!p)
        return ENOMEM;
    *memptr = p;
    return 0;
}

int pthread_sigmask(int, const sigset_t *, sigset_t *)
{
    return 0;
}

int pthread_kill(pthread_t, int)
{
    return 0;
}

void abort(void)
{
    os9_wtf_report_crash("abort()");
    ExitToShell();
    for (;;) {}
}

} // extern "C"
