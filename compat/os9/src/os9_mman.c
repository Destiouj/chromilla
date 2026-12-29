/* Classic Mac OS 9 mmap/munmap/mprotect/madvise backed by Temporary Memory
 * (TempNewHandle) with fallback to NewPtr.
 *
 * Why TempNewHandle?
 * Classic Mac OS 9 applications have a fixed partition ('SIZE' resource).
 * TempNewHandle allocates from the system's remaining free RAM outside the
 * application partition, letting WebKit WTF / JavaScriptCore allocate large
 * arenas without requiring a huge static Finder memory partition. */
#include <sys/mman.h>

#include <Multiverse.h>

#include <errno.h>
#include <stdint.h>
#include <string.h>

#define OS9_PAGE_SIZE 4096u
#define OS9_MAX_MAPPINGS 512

typedef struct Os9Mapping {
    void *aligned_ptr;
    Handle temp_handle; /* non-NULL when allocated via TempNewHandle */
    Ptr raw_ptr;        /* non-NULL when allocated via NewPtr */
    size_t length;
    int prot;
} Os9Mapping;

static Os9Mapping g_mappings[OS9_MAX_MAPPINGS];
static size_t g_total_bytes = 0;
static size_t g_tempmem_bytes = 0;
static size_t g_active_count = 0;

static size_t align_up(size_t v, size_t a)
{
    return (v + (a - 1)) & ~(a - 1);
}

void *mmap(void *addr, size_t length, int prot, int flags, int fd, off_t offset)
{
    (void)addr;
    (void)offset;

    if (length == 0) {
        errno = EINVAL;
        return MAP_FAILED;
    }
    if ((flags & MAP_ANON) == 0 && fd >= 0) {
        /* File-backed mmap is not yet supported on HFS/HFS+. */
        errno = ENOTSUP;
        return MAP_FAILED;
    }

    int slot = -1;
    for (int i = 0; i < OS9_MAX_MAPPINGS; ++i) {
        if (g_mappings[i].aligned_ptr == NULL) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        errno = ENOMEM;
        return MAP_FAILED;
    }

    size_t aligned_len = align_up(length, OS9_PAGE_SIZE);
    size_t alloc_size = aligned_len + OS9_PAGE_SIZE;

    Handle h = NULL;
    Ptr raw = NULL;
    OSErr err = noErr;

    /* Prefer Temporary Memory so WebKit can use RAM beyond the app partition. */
    h = TempNewHandle((Size)alloc_size, &err);
    if (h != NULL && err == noErr) {
        HLock(h);
        raw = *h;
    } else {
        h = NULL;
        raw = NewPtr((Size)alloc_size);
        if (raw == NULL) {
            errno = ENOMEM;
            return MAP_FAILED;
        }
    }

    uintptr_t base = (uintptr_t)raw;
    uintptr_t aligned = (base + (OS9_PAGE_SIZE - 1)) & ~(uintptr_t)(OS9_PAGE_SIZE - 1);
    void *ptr = (void *)aligned;

    /* POSIX anonymous mmap guarantees zero-initialized pages. */
    memset(ptr, 0, aligned_len);

    g_mappings[slot].aligned_ptr = ptr;
    g_mappings[slot].temp_handle = h;
    g_mappings[slot].raw_ptr = h ? NULL : raw;
    g_mappings[slot].length = aligned_len;
    g_mappings[slot].prot = prot;

    g_total_bytes += aligned_len;
    if (h != NULL) {
        g_tempmem_bytes += aligned_len;
    }
    ++g_active_count;
    return ptr;
}

int munmap(void *addr, size_t length)
{
    if (addr == NULL || addr == MAP_FAILED) {
        errno = EINVAL;
        return -1;
    }
    for (int i = 0; i < OS9_MAX_MAPPINGS; ++i) {
        if (g_mappings[i].aligned_ptr == addr) {
            /* Guard against POSIX partial-prefix trim munmap freeing an active mapping. */
            if (length > 0 && align_up(length, OS9_PAGE_SIZE) < g_mappings[i].length) {
                return 0;
            }
            g_total_bytes -= g_mappings[i].length;
            if (g_mappings[i].temp_handle != NULL) {
                g_tempmem_bytes -= g_mappings[i].length;
                HUnlock(g_mappings[i].temp_handle);
                DisposeHandle(g_mappings[i].temp_handle);
            } else if (g_mappings[i].raw_ptr != NULL) {
                DisposePtr(g_mappings[i].raw_ptr);
            }
            memset(&g_mappings[i], 0, sizeof(g_mappings[i]));
            --g_active_count;
            return 0;
        }
    }
    /* Ignore unmaps of sub-ranges or os9_aligned_alloc blocks gracefully. */
    return 0;
}

int mprotect(void *addr, size_t length, int prot)
{
    (void)addr;
    (void)length;
    (void)prot;
    /* Mac OS 9 has no per-page MMU protection; treat as a no-op success. */
    return 0;
}

int madvise(void *addr, size_t length, int advice)
{
    (void)addr;
    (void)length;
    (void)advice;
    return 0;
}

size_t os9_mmap_total_bytes(void)
{
    return g_total_bytes;
}

size_t os9_mmap_tempmem_bytes(void)
{
    return g_tempmem_bytes;
}

size_t os9_mmap_active_count(void)
{
    return g_active_count;
}

/* ---- Arbitrary power-of-two aligned allocator (for JSC 16 KB MarkedBlocks) ---- */

#define OS9_ALIGNED_MAGIC 0x4F533941u /* 'OS9A' */

typedef struct Os9AlignedHeader {
    uint32_t magic;
    Handle temp_handle;
    Ptr raw_ptr;
} Os9AlignedHeader;

void *os9_aligned_alloc(size_t alignment, size_t size)
{
    if (alignment < sizeof(void *)) alignment = sizeof(void *);
    /* Round alignment up to a power of two if needed */
    if ((alignment & (alignment - 1)) != 0) {
        size_t p = sizeof(void *);
        while (p < alignment && p != 0) p <<= 1;
        alignment = p ? p : 4096u;
    }
    if (size == 0) size = 1;

    size_t total = size + alignment + sizeof(Os9AlignedHeader);
    Handle h = NULL;
    Ptr raw = NULL;
    OSErr err = noErr;

    if (alignment >= 4096u || size >= 4096u) {
        h = TempNewHandle((Size)total, &err);
        if (h != NULL && err == noErr) {
            HLock(h);
            raw = *h;
        } else {
            h = NULL;
        }
    }
    if (raw == NULL) {
        raw = NewPtr((Size)total);
        if (raw == NULL) {
            errno = ENOMEM;
            return NULL;
        }
    }

    uintptr_t start = (uintptr_t)raw + sizeof(Os9AlignedHeader);
    uintptr_t aligned = (start + (alignment - 1)) & ~(uintptr_t)(alignment - 1);
    Os9AlignedHeader *hdr = ((Os9AlignedHeader *)aligned) - 1;
    hdr->magic = OS9_ALIGNED_MAGIC;
    hdr->temp_handle = h;
    hdr->raw_ptr = h ? NULL : raw;
    return (void *)aligned;
}

void os9_aligned_free(void *ptr)
{
    if (ptr == NULL) return;
    Os9AlignedHeader *hdr = ((Os9AlignedHeader *)ptr) - 1;
    if (hdr->magic != OS9_ALIGNED_MAGIC) {
        return;
    }
    Handle h = hdr->temp_handle;
    Ptr raw = hdr->raw_ptr;
    hdr->magic = 0;
    if (h != NULL) {
        HUnlock(h);
        DisposeHandle(h);
    } else if (raw != NULL) {
        DisposePtr(raw);
    }
}
