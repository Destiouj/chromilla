/* Classic Mac OS 9 <sys/mman.h> shim backed by Temporary Memory (TempNewHandle)
 * with fallback to NewPtr. Allows WebKit WTF / JSC to allocate multi-megabyte
 * regions outside the application's fixed SIZE partition. */
#ifndef CHROMILLA_OS9_SYS_MMAN_H_
#define CHROMILLA_OS9_SYS_MMAN_H_

#include <stddef.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PROT_NONE  0x0
#define PROT_READ  0x1
#define PROT_WRITE 0x2
#define PROT_EXEC  0x4

#define MAP_SHARED    0x01
#define MAP_PRIVATE   0x02
#define MAP_FIXED     0x10
#define MAP_ANON      0x20
#define MAP_ANONYMOUS MAP_ANON
#define MAP_FILE      0x00

#define MS_ASYNC      0x01
#define MS_INVALIDATE 0x02
#define MS_SYNC       0x04

#define MAP_FAILED ((void *)-1)

#define MADV_NORMAL     0
#define MADV_RANDOM     1
#define MADV_SEQUENTIAL 2
#define MADV_WILLNEED   3
#define MADV_DONTNEED   4
#define MADV_FREE       5

void *mmap(void *addr, size_t length, int prot, int flags, int fd, off_t offset);
int munmap(void *addr, size_t length);
int mprotect(void *addr, size_t length, int prot);
int madvise(void *addr, size_t length, int advice);
static inline int msync(void *addr, size_t length, int flags)
{
    (void)addr; (void)length; (void)flags;
    return 0;
}

/* Diagnostics: total bytes currently mapped via TempMem vs app heap. */
size_t os9_mmap_total_bytes(void);
size_t os9_mmap_tempmem_bytes(void);
size_t os9_mmap_active_count(void);

#ifdef __cplusplus
}
#endif

#endif /* CHROMILLA_OS9_SYS_MMAN_H_ */
