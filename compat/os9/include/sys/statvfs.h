/* Minimal <sys/statvfs.h> stub for Classic Mac OS 9 (Stage 1B WTF). */
#ifndef CHROMILLA_OS9_SYS_STATVFS_H_
#define CHROMILLA_OS9_SYS_STATVFS_H_

#include <errno.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct statvfs {
    unsigned long f_bsize;
    unsigned long f_frsize;
    uint64_t f_blocks;
    uint64_t f_bfree;
    uint64_t f_bavail;
    uint64_t f_files;
    uint64_t f_ffree;
    uint64_t f_favail;
    unsigned long f_fsid;
    unsigned long f_flag;
    unsigned long f_namemax;
};

static inline int statvfs(const char *path, struct statvfs *buf)
{
    (void)path;
    (void)buf;
    errno = ENOSYS;
    return -1;
}

#ifdef __cplusplus
}
#endif

#endif /* CHROMILLA_OS9_SYS_STATVFS_H_ */
