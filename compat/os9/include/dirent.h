/* Minimal <dirent.h> stub for Classic Mac OS 9 (Stage 1B WTF).
 * Stage 3 replaces directory enumeration with HFS+ PBGetCatInfo. */
#ifndef CHROMILLA_OS9_DIRENT_H_
#define CHROMILLA_OS9_DIRENT_H_

#include <errno.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

struct dirent {
    unsigned long d_ino;
    unsigned char d_type;
    char d_name[256];
};

typedef struct Os9DirStub DIR;

#ifndef DT_UNKNOWN
#define DT_UNKNOWN 0
#define DT_DIR     4
#define DT_REG     8
#define DT_LNK     10
#endif

static inline DIR *opendir(const char *name)
{
    (void)name;
    errno = ENOSYS;
    return NULL;
}

static inline struct dirent *readdir(DIR *dirp)
{
    (void)dirp;
    return NULL;
}

static inline int closedir(DIR *dirp)
{
    (void)dirp;
    return 0;
}

#ifdef __cplusplus
}
#endif

#endif /* CHROMILLA_OS9_DIRENT_H_ */
