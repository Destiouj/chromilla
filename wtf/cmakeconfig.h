/* Classic Mac OS 9 (PPC32 Big-Endian PEF, Retro68 GCC 16.1.0) cmakeconfig.h
 * for WebKitGTK 2.44.4 Source/WTF (Stage 1B). */
#ifndef CHROMILLA_WTF_CMAKECONFIG_H_
#define CHROMILLA_WTF_CMAKECONFIG_H_

#define HAVE_CONFIG_H 1

/* OS & Platform identity */
#ifndef WTF_OS_MACOS9
#define WTF_OS_MACOS9 1
#endif
#ifndef WTF_PLATFORM_MACOS9
#define WTF_PLATFORM_MACOS9 1
#endif

/* Use system malloc (newlib/AppHeap + TempMem mmap) instead of bmalloc/libpas */
#ifndef USE_SYSTEM_MALLOC
#define USE_SYSTEM_MALLOC 1
#endif
#ifndef USE_BMALLOC
#define USE_BMALLOC 0
#endif

/* Threading & Synchronization */
#define USE_PTHREADS 1
#define HAVE_PTHREAD_H 1
#define HAVE_PTHREAD_MAIN_NP 0
#define HAVE_PTHREAD_NP_H 0
#define HAVE_PTHREAD_MACH_THREAD_NP 0
#define HAVE_PTHREAD_SETSCHEDPARAM 0
#define HAVE_PTHREAD_SETNAME_NP 0
#define HAVE_PTHREAD_GETNAME_NP 0
#define HAVE_PTHREAD_GETATTR_NP 0
#define HAVE_PTHREAD_MUTEXATTR_SETTYPE 1

/* Memory & VM */
#define HAVE_MMAP 1
#define HAVE_MADV_FREE 0
#define HAVE_MADV_FREE_REUSE 0
#define HAVE_MADV_DONTNEED 1
#define HAVE_POSIX_MEMALIGN 0
#define HAVE_MEMALIGN 0
#define HAVE_ALIGNED_ALLOC 0

/* Headers & libc features present in Retro68 newlib / compat/os9 */
#define HAVE_STD_REMOVE_CVREF 1
#define HAVE_STDINT_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_STRINGS_H 1
#define HAVE_SYS_TIME_H 1
#define HAVE_SYS_PARAM_H 0
#define HAVE_SYS_TIMEB_H 0
#define HAVE_ERRNO_H 1
#define HAVE_SIGNAL_H 1
#define HAVE_UNISTD_H 1
#define HAVE_DLFCN_H 0
#define HAVE_BACKTRACE 0
#define HAVE_BACKTRACE_SYMBOLS 0
#define HAVE_SIGALTSTACK 0
#define HAVE_SIGACTION 0
#define HAVE_TM_GMTOFF 0
#define HAVE_TM_ZONE 0
#define HAVE_TIMEGM 0
#define HAVE_LOCALTIME_R 1
#define HAVE_STRPTIME 0
#define HAVE_STAT_BIRTHTIME 0
#define HAVE_ISDEBUGGERPRESENT 0
#define HAVE_MALLOC_TRIM 0
#define HAVE_STATX 0
#define HAVE_SYS_FS_TYPES_H 0
#define HAVE_LINUX_MEMFD_H 0
#define HAVE_MEMFD_CREATE 0
#define HAVE_PRCTL 0
#define HAVE_GETENTROPY 1
#define HAVE_OS_LOG 0
#define HAVE_SYSTEM_TRACE 0
#define HAVE_LIBBACKTRACE 0
#define HAVE_GCC_ATOMIC 1
#define HAVE_INT128_T 0

/* Features disabled on Stage 1B / Classic Mac OS 9 */
#define ENABLE_JIT 0
#define ENABLE_DFG_JIT 0
#define ENABLE_FTL_JIT 0
#define ENABLE_WEBASSEMBLY 0
#define ENABLE_C_LOOP 1
#define ENABLE_REMOTE_INSPECTOR 0
#define ENABLE_SAMPLING_PROFILER 0
#define ENABLE_RESOURCE_USAGE 0
#define ENABLE_GIGACAGE 0
#define ENABLE_PAS_ALLOCATOR 0
#define ENABLE_UNIFIED_AND_FREEZABLE_CONFIG_RECORD 0
#define USE_GIGACAGE 0
#define USE_LIBPAS 0
#define USE_GLIB 0
#define USE_COCOA_EVENT_LOOP 0
#define USE_GENERIC_EVENT_LOOP 1
#define USE_ISO_MALLOC 0
#define USE_ICU_UNICODE 1
#define WTF_USE_ICU_UNICODE 1
#define U_STATIC_IMPLEMENTATION 1

/* Static linking */
#define BUILDING_WITH_CMAKE 1
#define BUILDING_WTF 1
#define STATICALLY_LINKED_WITH_WTF 1

/* Suppress POSIX signals / crash reporting that don't exist on OS 9 */
#define USE_OS_RANDOMNESS 1

/* Package info */
#define WEBKIT_MAJOR_VERSION 2
#define WEBKIT_MINOR_VERSION 44
#define WEBKIT_MICRO_VERSION 4

#endif /* CHROMILLA_WTF_CMAKECONFIG_H_ */
