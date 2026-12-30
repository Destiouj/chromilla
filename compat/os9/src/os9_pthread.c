/* Classic Mac OS 9 POSIX threads shim built on ThreadsLib cooperative threads.
 *
 * All threads run cooperatively inside the Mac OS 9 blue task (Toolbox-safe),
 * matching Milla's proven Thread Manager pattern (coro_mac.c). Each thread
 * records its stack origin & size so JavaScriptCore's conservative GC can
 * query exact stack bounds via os9_thread_stack_bounds(). */
#include <pthread.h>
#include <os9_compat.h>

#include <Multiverse.h>

#include <errno.h>
#include <stdint.h>
#include <string.h>

typedef unsigned long MacThreadID;
typedef void *(*MacThreadEntry)(void *param);

enum { kMacCooperativeThread = 1 };
enum { kMacCreateIfNeeded = 4 };
enum { kMacNoThreadID = 0, kMacCurrentThreadID = 1, kMacApplicationThreadID = 2 };

extern pascal OSErr NewThread(unsigned long style, MacThreadEntry entry, void *param,
                              Size stack_size, unsigned long options, void **result,
                              MacThreadID *made);
extern pascal OSErr DisposeThread(MacThreadID thread, void *result, Boolean recycle);
extern pascal OSErr YieldToAnyThread(void);
extern pascal OSErr YieldToThread(MacThreadID thread);
extern pascal OSErr GetCurrentThread(MacThreadID *thread);
extern pascal OSErr ThreadCurrentStackSpace(MacThreadID thread, unsigned long *freeStack);

#define OS9_MAX_THREADS 32
#define OS9_MAX_TLS_KEYS 64
#define OS9_DEFAULT_STACK_SIZE (256u * 1024u)

typedef struct Os9ThreadSlot {
    int in_use;
    int finished;
    int detached;
    MacThreadID mac_id;
    void *(*entry)(void *);
    void *arg;
    void *retval;
    void *stack_origin;
    size_t stack_size;
    void *tls[OS9_MAX_TLS_KEYS];
} Os9ThreadSlot;

static Os9ThreadSlot g_threads[OS9_MAX_THREADS];
static int g_tls_used[OS9_MAX_TLS_KEYS];
static void (*g_tls_dtor[OS9_MAX_TLS_KEYS])(void *);
static int g_main_initialized = 0;

static void (*g_crash_handler)(const char *) = NULL;
static void (*g_trace_handler)(const char *) = NULL;

void os9_wtf_set_crash_handler(void (*handler)(const char *msg))
{
    g_crash_handler = handler;
}

void os9_wtf_report_crash(const char *msg)
{
    if (g_crash_handler) {
        g_crash_handler(msg ? msg : "WTFCrash");
    }
}

void os9_wtf_set_trace_handler(void (*handler)(const char *msg))
{
    g_trace_handler = handler;
}

void os9_wtf_trace(const char *msg)
{
    if (g_trace_handler && msg) {
        g_trace_handler(msg);
    }
}

void os9_refresh_main_stack_bounds(void)
{
    volatile char stack_anchor = 0;
    uintptr_t sp = (uintptr_t)&stack_anchor;
    /* Classic Mac OS 9 low-memory global CurStackBase lives at 0x0908.
     * Never overshoot past CurStackBase or conservative GC stack scanning
     * will read past the application partition into system memory! */
    uintptr_t cur_base = *(const volatile uintptr_t *)0x0908u;
    uintptr_t origin;
    if (cur_base >= sp && cur_base <= sp + (512u * 1024u)) {
        origin = cur_base & ~(uintptr_t)3u;
    } else {
        origin = (sp + 1024u) & ~(uintptr_t)3u;
    }
    size_t free_stack = (size_t)StackSpace();
    size_t used_stack = (origin > sp) ? (size_t)(origin - sp) : 0u;
    g_threads[0].in_use = 1;
    g_threads[0].mac_id = kMacApplicationThreadID;
    GetCurrentThread(&g_threads[0].mac_id);
    g_threads[0].stack_origin = (void *)origin;
    g_threads[0].stack_size = used_stack + free_stack;
    g_main_initialized = 1;
}

static void ensure_main_thread(void)
{
    if (g_main_initialized) {
        return;
    }
    os9_refresh_main_stack_bounds();
}

static int current_slot_index(void)
{
    ensure_main_thread();
    MacThreadID cur = kMacApplicationThreadID;
    GetCurrentThread(&cur);
    for (int i = 0; i < OS9_MAX_THREADS; ++i) {
        if (g_threads[i].in_use && g_threads[i].mac_id == cur) {
            return i;
        }
    }
    return 0;
}

static void run_tls_destructors(int idx)
{
    for (int pass = 0; pass < 4; ++pass) {
        int any = 0;
        for (int k = 0; k < OS9_MAX_TLS_KEYS; ++k) {
            void *val = g_threads[idx].tls[k];
            if (val != NULL && g_tls_used[k] && g_tls_dtor[k] != NULL) {
                g_threads[idx].tls[k] = NULL;
                g_tls_dtor[k](val);
                any = 1;
            }
        }
        if (!any) {
            break;
        }
    }
}

static void *os9_thread_trampoline(void *param)
{
    int idx = (int)(intptr_t)param;
    volatile char stack_top = 0;
    g_threads[idx].stack_origin = (void *)&stack_top;

    void *res = g_threads[idx].entry(g_threads[idx].arg);
    g_threads[idx].retval = res;
    run_tls_destructors(idx);
    g_threads[idx].finished = 1;
    if (g_threads[idx].detached) {
        g_threads[idx].in_use = 0;
    }
    return res;
}

int os9_is_main_thread(void)
{
    return current_slot_index() == 0;
}

void os9_thread_yield(void)
{
    YieldToAnyThread();
}

void os9_thread_stack_bounds(void **origin, void **end)
{
    int idx = current_slot_index();
    uintptr_t hi = (uintptr_t)g_threads[idx].stack_origin;
    size_t sz = g_threads[idx].stack_size ? g_threads[idx].stack_size : OS9_DEFAULT_STACK_SIZE;
    uintptr_t lo = (hi > sz) ? (hi - sz) : 0;
    if (origin) *origin = (void *)hi;
    if (end) *end = (void *)lo;
}

int pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                   void *(*start_routine)(void *), void *arg)
{
    ensure_main_thread();
    if (!thread || !start_routine) {
        return EINVAL;
    }
    int slot = -1;
    for (int i = 1; i < OS9_MAX_THREADS; ++i) {
        if (!g_threads[i].in_use) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        return EAGAIN;
    }

    size_t stack_size = OS9_DEFAULT_STACK_SIZE;
    int detached = 0;
    if (attr) {
        size_t req = 0;
        if (pthread_attr_getstacksize(attr, &req) == 0 && req >= 32768u) {
            stack_size = req;
        }
    }

    memset(&g_threads[slot], 0, sizeof(g_threads[slot]));
    g_threads[slot].in_use = 1;
    g_threads[slot].detached = detached;
    g_threads[slot].entry = start_routine;
    g_threads[slot].arg = arg;
    g_threads[slot].stack_size = stack_size;

    OSErr err = NewThread(kMacCooperativeThread, os9_thread_trampoline,
                          (void *)(intptr_t)slot, (Size)stack_size,
                          kMacCreateIfNeeded, NULL, &g_threads[slot].mac_id);
    if (err != noErr) {
        g_threads[slot].in_use = 0;
        return EAGAIN;
    }
    *thread = (pthread_t)(slot + 1);
    return 0;
}

int pthread_join(pthread_t thread, void **retval)
{
    int slot = (int)thread - 1;
    if (slot <= 0 || slot >= OS9_MAX_THREADS || !g_threads[slot].in_use) {
        return ESRCH;
    }
    unsigned long spins = 0;
    while (!g_threads[slot].finished) {
        if (++spins == 20000ul) {
            os9_wtf_trace("HANG: pthread_join spinning");
        }
        YieldToThread(g_threads[slot].mac_id);
    }
    if (retval) {
        *retval = g_threads[slot].retval;
    }
    g_threads[slot].in_use = 0;
    return 0;
}

int pthread_detach(pthread_t thread)
{
    int slot = (int)thread - 1;
    if (slot <= 0 || slot >= OS9_MAX_THREADS || !g_threads[slot].in_use) {
        return ESRCH;
    }
    if (g_threads[slot].finished) {
        g_threads[slot].in_use = 0;
    } else {
        g_threads[slot].detached = 1;
    }
    return 0;
}

pthread_t pthread_self(void)
{
    return (pthread_t)(current_slot_index() + 1);
}

int pthread_equal(pthread_t t1, pthread_t t2)
{
    return t1 == t2;
}

int pthread_attr_init(pthread_attr_t *attr)
{
    if (!attr) return EINVAL;
    memset(attr, 0, sizeof(*attr));
    return 0;
}

int pthread_attr_destroy(pthread_attr_t *attr)
{
    (void)attr;
    return 0;
}

int pthread_attr_setstacksize(pthread_attr_t *attr, size_t stacksize)
{
    if (!attr || stacksize < 16384u) return EINVAL;
    /* Store in first size_t slot if using newlib's struct or our fallback. */
    memcpy(attr, &stacksize, sizeof(size_t) <= sizeof(*attr) ? sizeof(size_t) : sizeof(*attr));
    return 0;
}

int pthread_attr_getstacksize(const pthread_attr_t *attr, size_t *stacksize)
{
    if (!attr || !stacksize) return EINVAL;
    size_t v = 0;
    memcpy(&v, attr, sizeof(size_t) <= sizeof(*attr) ? sizeof(size_t) : sizeof(*attr));
    *stacksize = v ? v : OS9_DEFAULT_STACK_SIZE;
    return 0;
}

int pthread_attr_setdetachstate(pthread_attr_t *attr, int detachstate)
{
    (void)attr;
    (void)detachstate;
    return 0;
}

int pthread_mutexattr_init(pthread_mutexattr_t *attr)
{
    if (!attr) return EINVAL;
    memset(attr, 0, sizeof(*attr));
    return 0;
}

int pthread_mutexattr_destroy(pthread_mutexattr_t *attr)
{
    (void)attr;
    return 0;
}

int pthread_mutexattr_settype(pthread_mutexattr_t *attr, int type)
{
    if (!attr) return EINVAL;
    memcpy(attr, &type, sizeof(int) <= sizeof(*attr) ? sizeof(int) : sizeof(*attr));
    return 0;
}

/* Note: Because Mac OS 9 ThreadsLib threads are strictly cooperative (a thread
 * only switches on explicit yield), a simple integer state word is atomic
 * between yields. We store lock state cleanly in a small side-table keyed by
 * mutex pointer so it works identically regardless of newlib's pthread_mutex_t
 * struct layout. */
#define OS9_MAX_LOCKS 2048

typedef struct Os9LockState {
    const void *key;
    pthread_t owner;
    int depth;
    int recursive;
} Os9LockState;

static Os9LockState g_locks[OS9_MAX_LOCKS];

static Os9LockState *find_or_create_lock(const void *key, int create)
{
    int free_idx = -1;
    for (int i = 0; i < OS9_MAX_LOCKS; ++i) {
        if (g_locks[i].key == key) {
            return &g_locks[i];
        }
        if (free_idx < 0 && g_locks[i].key == NULL) {
            free_idx = i;
        }
    }
    if (create && free_idx >= 0) {
        g_locks[free_idx].key = key;
        g_locks[free_idx].owner = 0;
        g_locks[free_idx].depth = 0;
        g_locks[free_idx].recursive = 0;
        return &g_locks[free_idx];
    }
    return NULL;
}

int pthread_mutex_init(pthread_mutex_t *mutex, const pthread_mutexattr_t *attr)
{
    if (!mutex) return EINVAL;
    memset(mutex, 0, sizeof(*mutex));
    Os9LockState *st = find_or_create_lock(mutex, 1);
    if (!st) return ENOMEM;
    if (attr) {
        int type = 0;
        memcpy(&type, attr, sizeof(int) <= sizeof(*attr) ? sizeof(int) : sizeof(*attr));
        st->recursive = (type == PTHREAD_MUTEX_RECURSIVE);
    }
    return 0;
}

int pthread_mutex_destroy(pthread_mutex_t *mutex)
{
    if (!mutex) return EINVAL;
    Os9LockState *st = find_or_create_lock(mutex, 0);
    if (st) {
        memset(st, 0, sizeof(*st));
    }
    return 0;
}

int pthread_mutex_lock(pthread_mutex_t *mutex)
{
    if (!mutex) return EINVAL;
    Os9LockState *st = find_or_create_lock(mutex, 1);
    if (!st) return ENOMEM;
    pthread_t me = pthread_self();
    unsigned long spins = 0;
    while (st->depth > 0 && st->owner != me) {
        if (++spins == 20000ul) {
            os9_wtf_trace("HANG: pthread_mutex_lock spinning");
        }
        YieldToAnyThread();
    }
    st->owner = me;
    ++st->depth;
    return 0;
}

int pthread_mutex_trylock(pthread_mutex_t *mutex)
{
    if (!mutex) return EINVAL;
    Os9LockState *st = find_or_create_lock(mutex, 1);
    if (!st) return ENOMEM;
    pthread_t me = pthread_self();
    if (st->depth > 0) {
        if (st->owner == me && st->recursive) {
            ++st->depth;
            return 0;
        }
        return EBUSY;
    }
    st->owner = me;
    st->depth = 1;
    return 0;
}

int pthread_mutex_unlock(pthread_mutex_t *mutex)
{
    if (!mutex) return EINVAL;
    Os9LockState *st = find_or_create_lock(mutex, 0);
    if (!st || st->depth <= 0) return EPERM;
    --st->depth;
    if (st->depth == 0) {
        st->owner = 0;
    }
    return 0;
}

typedef struct Os9CondState {
    const void *key;
    uint32_t seq;
} Os9CondState;

static Os9CondState g_conds[OS9_MAX_LOCKS];

static Os9CondState *find_or_create_cond(const void *key, int create)
{
    int free_idx = -1;
    for (int i = 0; i < OS9_MAX_LOCKS; ++i) {
        if (g_conds[i].key == key) return &g_conds[i];
        if (free_idx < 0 && g_conds[i].key == NULL) free_idx = i;
    }
    if (create && free_idx >= 0) {
        g_conds[free_idx].key = key;
        g_conds[free_idx].seq = 0;
        return &g_conds[free_idx];
    }
    return NULL;
}

int pthread_cond_init(pthread_cond_t *cond, const pthread_condattr_t *attr)
{
    (void)attr;
    if (!cond) return EINVAL;
    memset(cond, 0, sizeof(*cond));
    find_or_create_cond(cond, 1);
    return 0;
}

int pthread_cond_destroy(pthread_cond_t *cond)
{
    if (!cond) return EINVAL;
    Os9CondState *st = find_or_create_cond(cond, 0);
    if (st) memset(st, 0, sizeof(*st));
    return 0;
}

int pthread_cond_wait(pthread_cond_t *cond, pthread_mutex_t *mutex)
{
    if (!cond || !mutex) return EINVAL;
    Os9CondState *st = find_or_create_cond(cond, 1);
    if (!st) return ENOMEM;
    uint32_t seen = st->seq;
    pthread_mutex_unlock(mutex);
    unsigned long spins = 0;
    while (st->seq == seen) {
        if (++spins == 20000ul) {
            os9_wtf_trace("HANG: pthread_cond_wait spinning");
        }
        YieldToAnyThread();
    }
    pthread_mutex_lock(mutex);
    return 0;
}

int pthread_cond_timedwait(pthread_cond_t *cond, pthread_mutex_t *mutex,
                           const struct timespec *abstime)
{
    if (!cond || !mutex || !abstime) return EINVAL;
    Os9CondState *st = find_or_create_cond(cond, 1);
    if (!st) return ENOMEM;
    uint32_t seen = st->seq;
    pthread_mutex_unlock(mutex);
    int rc = 0;
    unsigned long spins = 0;
    while (st->seq == seen) {
        if (++spins == 20000ul) {
            os9_wtf_trace("HANG: pthread_cond_timedwait spinning");
        }
        struct timespec now;
        if (clock_gettime(CLOCK_REALTIME, &now) == 0) {
            if (now.tv_sec > abstime->tv_sec ||
                (now.tv_sec == abstime->tv_sec && now.tv_nsec >= abstime->tv_nsec)) {
                rc = ETIMEDOUT;
                break;
            }
        }
        YieldToAnyThread();
    }
    pthread_mutex_lock(mutex);
    return rc;
}

int pthread_cond_signal(pthread_cond_t *cond)
{
    if (!cond) return EINVAL;
    Os9CondState *st = find_or_create_cond(cond, 1);
    if (st) ++st->seq;
    return 0;
}

int pthread_cond_broadcast(pthread_cond_t *cond)
{
    return pthread_cond_signal(cond);
}

int pthread_rwlock_init(pthread_rwlock_t *rwlock, const pthread_rwlockattr_t *attr)
{
    (void)attr;
    if (!rwlock) return EINVAL;
    memset(rwlock, 0, sizeof(*rwlock));
    return 0;
}

int pthread_rwlock_destroy(pthread_rwlock_t *rwlock)
{
    (void)rwlock;
    return 0;
}

int pthread_rwlock_rdlock(pthread_rwlock_t *rwlock)
{
    return pthread_mutex_lock((pthread_mutex_t *)rwlock);
}

int pthread_rwlock_wrlock(pthread_rwlock_t *rwlock)
{
    return pthread_mutex_lock((pthread_mutex_t *)rwlock);
}

int pthread_rwlock_unlock(pthread_rwlock_t *rwlock)
{
    return pthread_mutex_unlock((pthread_mutex_t *)rwlock);
}

int pthread_once(pthread_once_t *once_control, void (*init_routine)(void))
{
    if (!once_control || !init_routine) return EINVAL;
    /* Use byte 0 regardless of newlib struct layout (PTHREAD_ONCE_INIT is {1,0} or {0}).
     * Track completed pointers in a small static set so it's 100% layout-independent. */
    static const void *done_ptrs[1024];
    static int done_count = 0;
    for (int i = 0; i < done_count; ++i) {
        if (done_ptrs[i] == once_control) {
            return 0;
        }
    }
    if (done_count < 1024) {
        done_ptrs[done_count++] = once_control;
    }
    init_routine();
    return 0;
}

int pthread_key_create(pthread_key_t *key, void (*destructor)(void *))
{
    if (!key) return EINVAL;
    for (int i = 0; i < OS9_MAX_TLS_KEYS; ++i) {
        if (!g_tls_used[i]) {
            g_tls_used[i] = 1;
            g_tls_dtor[i] = destructor;
            for (int t = 0; t < OS9_MAX_THREADS; ++t) {
                g_threads[t].tls[i] = NULL;
            }
            *key = (pthread_key_t)i;
            return 0;
        }
    }
    return EAGAIN;
}

int pthread_key_delete(pthread_key_t key)
{
    if (key >= OS9_MAX_TLS_KEYS || !g_tls_used[key]) return EINVAL;
    g_tls_used[key] = 0;
    g_tls_dtor[key] = NULL;
    return 0;
}

void *pthread_getspecific(pthread_key_t key)
{
    if (key >= OS9_MAX_TLS_KEYS || !g_tls_used[key]) return NULL;
    return g_threads[current_slot_index()].tls[key];
}

int pthread_setspecific(pthread_key_t key, const void *value)
{
    if (key >= OS9_MAX_TLS_KEYS || !g_tls_used[key]) return EINVAL;
    g_threads[current_slot_index()].tls[key] = (void *)value;
    return 0;
}
