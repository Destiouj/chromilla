// ChromillaProbe (Stage 0): verifies C++20 STL, 32-bit Big-Endian PowerPC ABI,
// TempMem mmap, ThreadsLib pthreads + GC stack bounds, and POSIX clocks on
// Classic Mac OS 9 before building WebKit WTF and JavaScriptCore CLoop.

#include <atomic>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

#include <os9_compat.h>
#include <pthread.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include <Multiverse.h>

namespace {

struct ProbeUI {
    WindowPtr win = nullptr;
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
    TextSize(10);
    short y = 18;
    for (const auto &line : ui.lines) {
        MoveTo(10, y);
        DrawText(const_cast<char *>(line.data()), 0, static_cast<short>(line.size()));
        y += 14;
    }
}

void ui_line(ProbeUI &ui, const std::string &line)
{
    if (ui.log) {
        std::fprintf(ui.log, "%s\n", line.c_str());
        std::fflush(ui.log);
    }
    ui.lines.push_back(line);
    if (!ui.win) return;
    SetPort(ui.win);
    TextFont(4);  // Monaco
    TextSize(10);
    short y = static_cast<short>(18 + (ui.lines.size() - 1) * 14);
    MoveTo(10, y);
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
}

static pthread_once_t g_once_ctrl = PTHREAD_ONCE_INIT;
static int g_once_hits = 0;
void once_fn(void)
{
    ++g_once_hits;
}

struct WorkerArgs {
    pthread_mutex_t *mtx;
    pthread_key_t key;
    int counter;
    bool tls_ok;
    bool stack_ok;
};

void *worker_entry(void *raw)
{
    auto *w = static_cast<WorkerArgs *>(raw);
    pthread_mutex_lock(w->mtx);
    w->counter += 41;
    pthread_mutex_unlock(w->mtx);

    int tag = 0x1234;
    pthread_setspecific(w->key, &tag);
    w->tls_ok = (pthread_getspecific(w->key) == &tag);

    void *hi = nullptr;
    void *lo = nullptr;
    os9_thread_stack_bounds(&hi, &lo);
    volatile char local_var = 0;
    uintptr_t sp = reinterpret_cast<uintptr_t>(&local_var);
    w->stack_ok = (hi > lo) && (sp <= reinterpret_cast<uintptr_t>(hi)) &&
                  (sp >= reinterpret_cast<uintptr_t>(lo));
    return reinterpret_cast<void *>(static_cast<intptr_t>(42));
}

void ui_wait_quit(ProbeUI &ui)
{
    ui_line(ui, "");
    ui_line(ui, "Click mouse or press any key to quit.");
    EventRecord ev;
    for (;;) {
        if (WaitNextEvent(everyEvent, &ev, 10, nullptr)) {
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

    Rect wr = {50, 40, 440, 600};
    ui.win = NewCWindow(nullptr, &wr,
                        reinterpret_cast<ConstStr255Param>("\pChromilla Stage 0 Probe"),
                        true, documentProc, reinterpret_cast<WindowPtr>(-1), false, 0);
    if (ui.win) {
        SetPort(ui.win);
        TextFont(4);  // Monaco
        TextSize(10);
    }

    char buf[160];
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
    bool abi_ok = (sizeof(void *) == 4) && (std::endian::native == std::endian::big);
    ui_check(ui, "ppc32-big-endian", abi_ok,
             std::string("ptr=") + std::to_string(sizeof(void *)) +
                 (std::endian::native == std::endian::big ? " BE" : " LE"));

    // 2. C++20 STL + atomics
    std::vector<int> vec = {1, 2, 3, 4};
    std::span<int> sp(vec);
    std::unordered_map<std::string, int> map = {{"webkit", 2444}};
    std::variant<int, std::string> var = std::string("cloop");
    std::optional<int> opt = map["webkit"];
    std::atomic<uint32_t> atom{10};
    atom.fetch_add(32);
    bool stl_ok = (sp.size() == 4) && (opt.value_or(0) == 2444) &&
                  (std::get<std::string>(var) == "cloop") && (atom.load() == 42);
    ui_check(ui, "cpp20-stl-atomic", stl_ok);

    // 3. TempMem mmap / munmap (4 MB allocation outside app partition)
    constexpr size_t kMapSize = 4u * 1024u * 1024u;
    void *mem = mmap(nullptr, kMapSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    bool mmap_ok = (mem != MAP_FAILED) && ((reinterpret_cast<uintptr_t>(mem) & 4095u) == 0);
    size_t tm_bytes = os9_mmap_tempmem_bytes();
    if (mmap_ok) {
        auto *bytes = static_cast<uint8_t *>(mem);
        // Verify zero-init and read/write across ends of the 4 MB region
        mmap_ok = (bytes[0] == 0 && bytes[kMapSize - 1] == 0);
        bytes[0] = 0xCA;
        bytes[kMapSize - 1] = 0xFE;
        mmap_ok = mmap_ok && (bytes[0] == 0xCA && bytes[kMapSize - 1] == 0xFE);
        mmap_ok = mmap_ok && (mprotect(mem, kMapSize, PROT_READ) == 0);
        mmap_ok = mmap_ok && (madvise(mem, kMapSize, MADV_DONTNEED) == 0);
        mmap_ok = mmap_ok && (munmap(mem, kMapSize) == 0);
        mmap_ok = mmap_ok && (os9_mmap_active_count() == 0);
    }
    std::snprintf(buf, sizeof(buf), "4 MB, TempMem=%lu KB",
                  static_cast<unsigned long>(tm_bytes / 1024));
    ui_check(ui, "os9-mmap-tempmem", mmap_ok, buf);

    // 4. pthreads (ThreadsLib cooperative thread + mutex + TLS + once + GC stack bounds)
    pthread_once(&g_once_ctrl, once_fn);
    pthread_once(&g_once_ctrl, once_fn);
    pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
    pthread_key_t key = 0;
    bool key_ok = (pthread_key_create(&key, nullptr) == 0);
    WorkerArgs args{&mtx, key, 1, false, false};
    pthread_t th = 0;
    void *ret = nullptr;
    bool th_ok = key_ok && (pthread_create(&th, nullptr, worker_entry, &args) == 0) &&
                 (pthread_join(th, &ret) == 0) &&
                 (reinterpret_cast<intptr_t>(ret) == 42) &&
                 (args.counter == 42) && args.tls_ok && args.stack_ok && (g_once_hits == 1);
    if (key_ok) {
        pthread_key_delete(key);
    }
    ui_check(ui, "os9-pthread-threadslib", th_ok,
             std::string("tls=") + (args.tls_ok ? "1" : "0") +
                 " stack=" + (args.stack_ok ? "1" : "0"));

    // 5. clock_gettime + sysconf + getentropy
    struct timespec t0 {}, t1 {}, wall {};
    bool clk_ok = (clock_gettime(CLOCK_MONOTONIC, &t0) == 0) &&
                  (usleep(2000) == 0) &&
                  (clock_gettime(CLOCK_MONOTONIC, &t1) == 0) &&
                  (clock_gettime(CLOCK_REALTIME, &wall) == 0);
    int64_t dt_us = (static_cast<int64_t>(t1.tv_sec - t0.tv_sec) * 1000000LL) +
                    (static_cast<int64_t>(t1.tv_nsec - t0.tv_nsec) / 1000LL);
    uint8_t rnd[32] = {};
    bool ent_ok = (getentropy(rnd, sizeof(rnd)) == 0);
    uint8_t or_all = 0;
    for (uint8_t b : rnd) or_all |= b;
    bool sys_ok = clk_ok && (dt_us >= 1000) && (sysconf(_SC_PAGESIZE) == 4096) &&
                  ent_ok && (or_all != 0);
    std::snprintf(buf, sizeof(buf), "dt=%ld us, page=%ld",
                  static_cast<long>(dt_us), sysconf(_SC_PAGESIZE));
    ui_check(ui, "os9-clock-sysconf-entropy", sys_ok, buf);

    std::snprintf(buf, sizeof(buf), "Summary: %d passed, %d failed", ui.passed, ui.failed);
    ui_line(ui, "");
    ui_line(ui, buf);

    if (ui.log) {
        std::fclose(ui.log);
    }
    ui_wait_quit(ui);
    return ui.failed ? 1 : 0;
}
