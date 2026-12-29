// ChromillaProbe (Stage 0): comprehensive Classic Mac OS 9 WebKit-readiness
// probe with a built-in Open Transport HTTP log server on port 8080.
//
// Pull results remotely from any machine on the LAN:
//   curl http://<mac-ip>:8080/log
//   curl http://<mac-ip>:8080/status
//   curl http://<mac-ip>:8080/quit

#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

#include <os9_compat.h>
#include <os9_http_log.h>
#include <pthread.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include <Multiverse.h>

namespace {

constexpr uint16_t kHttpPort = 8080;

struct ProbeUI {
    WindowPtr win = nullptr;
    Os9HttpLogServer *http = nullptr;
    std::vector<std::string> lines;
    int passed = 0;
    int failed = 0;
    FILE *log = nullptr;
};

void ui_redraw(ProbeUI &ui)
{
    if (!ui.win) return;
    SetPort(ui.win);
    Rect bounds = ui.win->portRect;
    EraseRect(&bounds);
    TextFont(4);  // Monaco
    TextSize(9);
    short y = 14;
    for (const auto &line : ui.lines) {
        MoveTo(8, y);
        DrawText(const_cast<char *>(line.data()), 0, static_cast<short>(line.size()));
        y += 12;
    }
}

void ui_line(ProbeUI &ui, const std::string &line)
{
    if (ui.log) {
        std::fprintf(ui.log, "%s\n", line.c_str());
        std::fflush(ui.log);
    }
    if (ui.http) {
        os9_http_log_append(ui.http, line.c_str());
        os9_http_log_poll(ui.http);
    }
    ui.lines.push_back(line);
    if (!ui.win) return;
    SetPort(ui.win);
    TextFont(4);
    TextSize(9);
    short y = static_cast<short>(14 + (ui.lines.size() - 1) * 12);
    MoveTo(8, y);
    DrawText(const_cast<char *>(line.data()), 0, static_cast<short>(line.size()));
}

void ui_check(ProbeUI &ui, const char *name, bool ok, const std::string &detail = "")
{
    if (ok) {
        ++ui.passed;
    } else {
        ++ui.failed;
    }
    std::string msg = std::string(ok ? "PASS " : "FAIL ") + name;
    if (!detail.empty()) {
        msg += " (" + detail + ")";
    }
    ui_line(ui, msg);
    if (ui.http) {
        os9_http_log_set_status(ui.http, 0, ui.passed, ui.failed, 0);
    }
}

// ---- Test helpers ----

struct BaseRtti {
    virtual ~BaseRtti() = default;
    virtual int id() const { return 1; }
};
struct DerivedRtti : BaseRtti {
    int id() const override { return 2; }
};

static pthread_once_t g_once_ctrl = PTHREAD_ONCE_INIT;
static int g_once_hits = 0;
void once_fn(void)
{
    ++g_once_hits;
}

static int g_tls_dtor_hits = 0;
void tls_dtor(void *p)
{
    if (p) ++g_tls_dtor_hits;
}

struct WorkerArgs {
    pthread_mutex_t *mtx;
    pthread_cond_t *cv;
    pthread_key_t key;
    int ready;
    int counter;
    bool tls_ok;
    bool stack_ok;
    size_t stack_span;
};

void *worker_entry(void *raw)
{
    auto *w = static_cast<WorkerArgs *>(raw);

    // Test TLS + destructor firing on exit
    static int tls_sentinel = 0x55AA;
    pthread_setspecific(w->key, &tls_sentinel);
    w->tls_ok = (pthread_getspecific(w->key) == &tls_sentinel);

    // Test stack bounds for JSC conservative GC
    void *hi = nullptr;
    void *lo = nullptr;
    os9_thread_stack_bounds(&hi, &lo);
    volatile char local_var = 0;
    uintptr_t sp = reinterpret_cast<uintptr_t>(&local_var);
    w->stack_span = (hi > lo) ? (reinterpret_cast<uintptr_t>(hi) - reinterpret_cast<uintptr_t>(lo)) : 0;
    w->stack_ok = (hi > lo) && (sp <= reinterpret_cast<uintptr_t>(hi)) &&
                  (sp >= reinterpret_cast<uintptr_t>(lo));

    // Signal main thread via condvar
    pthread_mutex_lock(w->mtx);
    w->counter += 41;
    w->ready = 1;
    pthread_cond_signal(w->cv);
    pthread_mutex_unlock(w->mtx);

    return reinterpret_cast<void *>(static_cast<intptr_t>(42));
}

bool test_fastmem_all_alignments()
{
    uint8_t src[160], dst[160], ref[160];
    for (size_t i = 0; i < sizeof(src); ++i) {
        src[i] = static_cast<uint8_t>((i * 37u + 13u) & 0xFFu);
    }
    // All 16 (src%4, dst%4) alignment pairs for memcpy
    for (size_t so = 0; so < 4; ++so) {
        for (size_t doff = 0; doff < 4; ++doff) {
            for (size_t len : {size_t(1), size_t(7), size_t(16), size_t(31), size_t(97)}) {
                std::memset(dst, 0xA5, sizeof(dst));
                std::memcpy(dst + doff, src + so, len);
                for (size_t k = 0; k < len; ++k) {
                    if (dst[doff + k] != src[so + k]) return false;
                }
            }
        }
    }
    // Overlapping memmove forward & backward
    std::memcpy(dst, src, 128);
    std::memcpy(ref, src, 128);
    std::memmove(dst + 13, dst + 3, 73);
    for (size_t k = 73; k > 0; --k) ref[13 + k - 1] = ref[3 + k - 1];
    if (std::memcmp(dst, ref, 128) != 0) return false;

    std::memcpy(dst, src, 128);
    std::memcpy(ref, src, 128);
    std::memmove(dst + 5, dst + 19, 71);
    for (size_t k = 0; k < 71; ++k) ref[5 + k] = ref[19 + k];
    return std::memcmp(dst, ref, 128) == 0;
}

void ui_serve_loop(ProbeUI &ui)
{
    EventRecord ev;
    for (;;) {
        if (ui.http) {
            os9_http_log_poll(ui.http);
            if (os9_http_log_quit_requested(ui.http)) {
                break;
            }
        }
        if (WaitNextEvent(everyEvent, &ev, 2, nullptr)) {
            if (ev.what == mouseDown || ev.what == keyDown) {
                break;
            }
            if (ev.what == updateEvt) {
                WindowPtr w = reinterpret_cast<WindowPtr>(ev.message);
                BeginUpdate(w);
                if (w == ui.win) {
                    ui_redraw(ui);
                }
                EndUpdate(w);
            }
        }
    }
}

}  // namespace

int main()
{
    // Give the main thread 1 MB of stack and expand the app heap to full SIZE.
    SetApplLimit(GetApplLimit() - 1024 * 1024);
    MaxApplZone();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(nullptr);
    InitCursor();

    ProbeUI ui;
    ui.log = std::fopen("ChromillaProbe.log", "w");
    ui.http = os9_http_log_start(kHttpPort);

    Rect wr = {40, 20, 440, 620};
    ui.win = NewCWindow(nullptr, &wr,
                        reinterpret_cast<ConstStr255Param>("\pChromilla Stage 0 Probe"),
                        true, documentProc, reinterpret_cast<WindowPtr>(-1), false, 0);
    if (ui.win) {
        SetPort(ui.win);
        TextFont(4);
        TextSize(9);
    }

    // Give Open Transport up to ~1.5s to open & bind the HTTP log listener
    if (ui.http) {
        unsigned long t0 = static_cast<unsigned long>(TickCount());
        while (os9_http_log_ready(ui.http) == 0 &&
               (static_cast<unsigned long>(TickCount()) - t0) < 90u) {
            os9_http_log_poll(ui.http);
            EventRecord ev;
            WaitNextEvent(everyEvent, &ev, 1, nullptr);
        }
    }

    char buf[200];
    std::snprintf(buf, sizeof(buf),
                  "Chromilla Stage 0 Probe (GCC %d.%d.%d, C++%ld)",
                  __GNUC__, __GNUC_MINOR__, __GNUC_PATCHLEVEL__, __cplusplus);
    ui_line(ui, buf);
    std::snprintf(buf, sizeof(buf),
                  "App heap free: %ld KB | TempMem free: %lu KB | Stack: %ld KB",
                  static_cast<long>(FreeMem() / 1024),
                  static_cast<unsigned long>(os9_free_temp_mem() / 1024),
                  static_cast<long>(StackSpace() / 1024));
    ui_line(ui, buf);

    // 1. Architecture / ABI check
    bool abi_ok = (sizeof(void *) == 4) && (sizeof(size_t) == 4) &&
                  (std::endian::native == std::endian::big);
    ui_check(ui, "ppc32-big-endian", abi_ok,
             std::string("ptr=") + std::to_string(sizeof(void *)) +
                 (std::endian::native == std::endian::big ? " BE" : " LE"));

    // 2. IEEE-754 double bit layout (JSC 64-bit NaN-boxing on 32-bit BE PPC)
    uint64_t bits_neg0 = std::bit_cast<uint64_t>(-0.0);
    uint64_t bits_one = std::bit_cast<uint64_t>(1.0);
    uint64_t bits_inf = std::bit_cast<uint64_t>(std::numeric_limits<double>::infinity());
    uint64_t bits_nan = std::bit_cast<uint64_t>(std::numeric_limits<double>::quiet_NaN());
    bool nanbox_ok = (bits_neg0 == 0x8000000000000000ULL) &&
                     (bits_one == 0x3FF0000000000000ULL) &&
                     (bits_inf == 0x7FF0000000000000ULL) &&
                     ((bits_nan & 0x7FF0000000000000ULL) == 0x7FF0000000000000ULL) &&
                     ((bits_nan & 0x000FFFFFFFFFFFFFULL) != 0);
    std::snprintf(buf, sizeof(buf), "1.0=0x%08lx%08lx",
                  static_cast<unsigned long>(bits_one >> 32),
                  static_cast<unsigned long>(bits_one & 0xFFFFFFFFu));
    ui_check(ui, "ieee754-jsc-nanbox", nanbox_ok, buf);

    // 3. C++20 STL + 32/64-bit atomics + exceptions + RTTI
    std::vector<int> vec = {1, 2, 3, 4};
    std::span<int> sp(vec);
    std::unordered_map<std::string, int> map = {{"webkit", 2444}};
    std::variant<int, std::string> var = std::string("cloop");
    std::optional<int> opt = map["webkit"];
    std::atomic<uint32_t> a32{10};
    a32.fetch_add(32);
    std::atomic<uint64_t> a64{0x100000000ULL};
    a64.fetch_add(42);
    bool exc_ok = false;
    try {
        throw std::runtime_error("probe");
    } catch (const std::runtime_error &e) {
        exc_ok = (std::strcmp(e.what(), "probe") == 0);
    }
    DerivedRtti dr;
    BaseRtti *br = &dr;
    bool rtti_ok = (dynamic_cast<DerivedRtti *>(br) != nullptr) && (br->id() == 2);
    bool stl_ok = (sp.size() == 4) && (opt.value_or(0) == 2444) &&
                  (std::get<std::string>(var) == "cloop") &&
                  (a32.load() == 42) && (a64.load() == 0x10000002AULL) &&
                  exc_ok && rtti_ok;
    ui_check(ui, "cpp20-stl-atomic64-eh-rtti", stl_ok);

    // 4. libm functions required by JSC Math.*
    bool math_ok = (std::abs(std::cbrt(27.0) - 3.0) < 1e-12) &&
                   (std::abs(std::hypot(3.0, 4.0) - 5.0) < 1e-12) &&
                   (std::abs(std::expm1(0.0)) < 1e-15) &&
                   (std::abs(std::log1p(0.0)) < 1e-15) &&
                   (std::trunc(-3.7) == -3.0) &&
                   (std::copysign(1.0, -2.0) == -1.0);
    ui_check(ui, "libm-jsc-math", math_ok);

    // 5. fastmem big-endian unaligned & overlapping memcpy/memmove
    ui_check(ui, "fastmem-unaligned-overlap", test_fastmem_all_alignments());

    // 6. Multi-region TempMem mmap stress (1 MB + 4 MB + 8 MB = 13 MB)
    const size_t sizes[3] = {1u << 20, 4u << 20, 8u << 20};
    void *ptrs[3] = {nullptr, nullptr, nullptr};
    bool mmap_ok = true;
    for (int i = 0; i < 3; ++i) {
        ptrs[i] = mmap(nullptr, sizes[i], PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (ptrs[i] == MAP_FAILED || (reinterpret_cast<uintptr_t>(ptrs[i]) & 4095u) != 0) {
            mmap_ok = false;
            ptrs[i] = nullptr;
            break;
        }
        auto *b = static_cast<uint8_t *>(ptrs[i]);
        if (b[0] != 0 || b[sizes[i] - 1] != 0) mmap_ok = false;
        b[0] = static_cast<uint8_t>(0xA0 + i);
        b[sizes[i] - 1] = static_cast<uint8_t>(0xB0 + i);
        if (mprotect(ptrs[i], sizes[i], PROT_READ) != 0) mmap_ok = false;
        if (madvise(ptrs[i], sizes[i], MADV_DONTNEED) != 0) mmap_ok = false;
    }
    size_t peak_total = os9_mmap_total_bytes();
    size_t peak_tm = os9_mmap_tempmem_bytes();
    // Unmap out of order (1, 0, 2)
    for (int idx : {1, 0, 2}) {
        if (ptrs[idx]) {
            auto *b = static_cast<uint8_t *>(ptrs[idx]);
            if (b[0] != static_cast<uint8_t>(0xA0 + idx) ||
                b[sizes[idx] - 1] != static_cast<uint8_t>(0xB0 + idx)) {
                mmap_ok = false;
            }
            if (munmap(ptrs[idx], sizes[idx]) != 0) mmap_ok = false;
        }
    }
    mmap_ok = mmap_ok && (os9_mmap_active_count() == 0) && (os9_mmap_total_bytes() == 0);
    std::snprintf(buf, sizeof(buf), "peak=%lu KB, TempMem=%lu KB",
                  static_cast<unsigned long>(peak_total / 1024),
                  static_cast<unsigned long>(peak_tm / 1024));
    ui_check(ui, "os9-mmap-tempmem-13mb", mmap_ok, buf);

    // 7. pthreads: once, recursive mutex, condvar handoff, TLS dtor, main+worker GC stack bounds
    pthread_once(&g_once_ctrl, once_fn);
    pthread_once(&g_once_ctrl, once_fn);

    pthread_mutexattr_t mattr;
    pthread_mutexattr_init(&mattr);
    pthread_mutexattr_settype(&mattr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_t rmtx;
    pthread_mutex_init(&rmtx, &mattr);
    bool rec_ok = (pthread_mutex_lock(&rmtx) == 0) && (pthread_mutex_lock(&rmtx) == 0) &&
                  (pthread_mutex_unlock(&rmtx) == 0) && (pthread_mutex_unlock(&rmtx) == 0);
    pthread_mutex_destroy(&rmtx);
    pthread_mutexattr_destroy(&mattr);

    void *mhi = nullptr, *mlo = nullptr;
    os9_thread_stack_bounds(&mhi, &mlo);
    volatile char main_local = 0;
    uintptr_t msp = reinterpret_cast<uintptr_t>(&main_local);
    bool main_stack_ok = (mhi > mlo) && (msp <= reinterpret_cast<uintptr_t>(mhi)) &&
                         (msp >= reinterpret_cast<uintptr_t>(mlo));

    pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
    pthread_key_t key = 0;
    bool key_ok = (pthread_key_create(&key, tls_dtor) == 0);
    WorkerArgs args{&mtx, &cv, key, 0, 1, false, false, 0};
    pthread_t th = 0;
    void *ret = nullptr;
    bool create_ok = key_ok && (pthread_create(&th, nullptr, worker_entry, &args) == 0);
    bool cond_ok = false;
    if (create_ok) {
        pthread_mutex_lock(&mtx);
        while (!args.ready) {
            pthread_cond_wait(&cv, &mtx);
        }
        cond_ok = (args.ready == 1 && args.counter == 42);
        pthread_mutex_unlock(&mtx);
    }
    bool join_ok = create_ok && (pthread_join(th, &ret) == 0) &&
                   (reinterpret_cast<intptr_t>(ret) == 42);
    if (key_ok) pthread_key_delete(key);

    bool th_ok = rec_ok && main_stack_ok && cond_ok && join_ok &&
                 args.tls_ok && (g_tls_dtor_hits == 1) && args.stack_ok && (g_once_hits == 1);
    std::snprintf(buf, sizeof(buf), "cond=%d dtor=%d wstack=%lu KB",
                  cond_ok ? 1 : 0, g_tls_dtor_hits,
                  static_cast<unsigned long>(args.stack_span / 1024));
    ui_check(ui, "os9-pthread-cond-tls-gcstack", th_ok, buf);

    // 8. clock_gettime + sysconf + getentropy + file I/O
    struct timespec t0 {}, t1 {}, wall {};
    bool clk_ok = (clock_gettime(CLOCK_MONOTONIC, &t0) == 0) &&
                  (usleep(2000) == 0) &&
                  (clock_gettime(CLOCK_MONOTONIC, &t1) == 0) &&
                  (clock_gettime(CLOCK_REALTIME, &wall) == 0);
    int64_t dt_us = (static_cast<int64_t>(t1.tv_sec - t0.tv_sec) * 1000000LL) +
                    (static_cast<int64_t>(t1.tv_nsec - t0.tv_nsec) / 1000LL);
    uint8_t r1[32] = {}, r2[32] = {};
    bool ent_ok = (getentropy(r1, sizeof(r1)) == 0) &&
                  (getentropy(r2, sizeof(r2)) == 0) &&
                  (std::memcmp(r1, r2, sizeof(r1)) != 0);
    bool file_ok = false;
    if (FILE *fp = std::fopen("ChromillaProbe.tmp", "wb+")) {
        const char msg[] = "webkit-os9-io-ok";
        char rbuf[32] = {};
        if (std::fwrite(msg, 1, sizeof(msg), fp) == sizeof(msg) &&
            std::fseek(fp, 0, SEEK_SET) == 0 &&
            std::fread(rbuf, 1, sizeof(msg), fp) == sizeof(msg)) {
            file_ok = (std::memcmp(msg, rbuf, sizeof(msg)) == 0);
        }
        std::fclose(fp);
        std::remove("ChromillaProbe.tmp");
    }
    bool sys_ok = clk_ok && (dt_us >= 1000) && (sysconf(_SC_PAGESIZE) == 4096) &&
                  (sysconf(_SC_NPROCESSORS_ONLN) == 1) && ent_ok && file_ok;
    std::snprintf(buf, sizeof(buf), "dt=%ld us, wall=%ld, io=%d",
                  static_cast<long>(dt_us), static_cast<long>(wall.tv_sec), file_ok ? 1 : 0);
    ui_check(ui, "os9-clock-entropy-fileio", sys_ok, buf);

    // 9. Open Transport HTTP log server status
    char ip_str[32] = "0.0.0.0";
    int http_ready = os9_http_log_ready(ui.http);
    if (ui.http) {
        os9_http_log_ip(ui.http, ip_str, sizeof(ip_str));
    }
    std::snprintf(buf, sizeof(buf), "http://%s:%u/log", ip_str,
                  static_cast<unsigned>(kHttpPort));
    ui_check(ui, "os9-ot-http-server", http_ready == 1, buf);

    std::snprintf(buf, sizeof(buf), "Summary: %d passed, %d failed", ui.passed, ui.failed);
    ui_line(ui, "");
    ui_line(ui, buf);

    if (ui.http) {
        os9_http_log_set_status(ui.http, 0, ui.passed, ui.failed, 1);
    }
    if (http_ready == 1) {
        std::snprintf(buf, sizeof(buf),
                      "Serving log: http://%s:%u/log  (or /status, /quit)",
                      ip_str, static_cast<unsigned>(kHttpPort));
        ui_line(ui, buf);
    }
    ui_line(ui, "Click mouse, press key, or GET /quit to exit.");

    if (ui.log) {
        std::fclose(ui.log);
        ui.log = nullptr;
    }
    ui_serve_loop(ui);
    if (ui.http) {
        os9_http_log_stop(ui.http);
    }
    return ui.failed ? 1 : 0;
}
