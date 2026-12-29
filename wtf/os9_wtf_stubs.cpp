/* Classic Mac OS 9 platform glue & tiny missing POSIX stubs for WebKit WTF. */
#include <os9_compat.h>
#include <Multiverse.h>

#include <errno.h>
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

} // extern "C"
