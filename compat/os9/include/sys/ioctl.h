#ifndef OS9_COMPAT_SYS_IOCTL_H
#define OS9_COMPAT_SYS_IOCTL_H

#ifdef __cplusplus
extern "C" {
#endif

static inline int ioctl(int fd, unsigned long request, ...)
{
    (void)fd;
    (void)request;
    return -1;
}

#ifdef __cplusplus
}
#endif

#endif /* OS9_COMPAT_SYS_IOCTL_H */
