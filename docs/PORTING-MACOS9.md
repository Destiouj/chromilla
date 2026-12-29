# Porting WebKit to Classic Mac OS 9 (PPC32 Big-Endian PEF)

## Why WebKit + JSC CLoop instead of Chromium 150

1. **Zero Rust, pure C++20:** Retro68 ships GCC 16.1.0 (`powerpc-apple-macos-g++`), which supports C++20/C++23 natively with `libstdc++` and `MakePEF`. Chromium 150 requires Clang 23 + `rustc` (no PEF target).
2. **Native 32-bit Big-Endian PowerPC JS engine:** V8 has no 32-bit PowerPC backend (not even for `--jitless`). JavaScriptCore's `ENABLE_C_LOOP=ON` generates a pure C++ LLInt interpreter (`LLIntAssembly.h`) that works natively on 32-bit big-endian PowerPC with zero assembly.
3. **Proven on G4 hardware:** Wayfarer (MorphOS) runs modern WebKit on 32-bit Big-Endian PowerPC G4 Macs — the exact same CPUs as Classic Mac OS 9.
4. **Single-process & software rasterization:** WebKit 2.44.4 still includes the mature **Cairo** software rendering pipeline (straight into a 32-bit ARGB pixel buffer → QuickDraw `GWorld` via `CopyBits`) and cleanly separates `WTF` → `JavaScriptCore` → `WebCore` for single-process embedding.

## Pinned Upstream Base

- **Toolchain:** Retro68 commit `a4a389c41e90b1095a40ccf13f28678b6cfbba86` (GCC 16.1.0, `powerpc-apple-macos`, Multiversal Interfaces, `MakePEF`).
- **WebKit base:** `webkitgtk-2.44.4.tar.xz` (`SHA-256: 2ce4ec1b78413035037aba8326b31ed72696626b7bea7bace5e46ac0d8cbe796`).

## Classic Mac OS 9 Compatibility Layer (`compat/os9/`)

| POSIX / Engine Primitive | Mac OS 9 Implementation | Notes |
|---|---|---|
| `mmap` / `munmap` / `mprotect` / `madvise` | `TempNewHandle` + `HLock` (fallback `NewPtr`) | Allocates outside the app's `SIZE` partition so WebKit/JSC can use all available system RAM; page-aligned (4 KB). |
| `pthread_*` | `ThreadsLib` cooperative threads + static TLS table | Supports `pthread_self`, `pthread_mutex`, `pthread_cond`, `pthread_once`, `pthread_key`, `pthread_create`/`join`, plus `os9_thread_stack_bounds()` for JSC conservative GC scanning. |
| `clock_gettime` / `nanosleep` / `usleep` | `Microseconds()` + `GetDateTime()` | Converts Mac epoch (1904-01-01) to Unix epoch (1970-01-01, delta `2082844800`). |
| `sysconf` / `getentropy` | `4096` page size, `1` CPU, `Microseconds`/`TickCount` mixer | Replaces OS entropy before Open Transport / Milla's full entropy pool starts. |
| `memcpy` / `memmove` | `fastmem.c` (from Milla) | Word-aligned big-endian copies replacing newlib's slow bytewise fallback. |

## Stage Progression

- **Stage 0 (`ChromillaProbe`):** Verifies C++20 STL, big-endian 32-bit ABI, TempMem `mmap` (4 MB+ outside partition), cooperative `ThreadsLib` pthreads + stack bounds, and monotonic/realtime clocks on Mac OS 9.
- **Stage 1 (`wtf_probe`):** Compiles `Source/WTF` (`USE_SYSTEM_MALLOC=1`, `OS(MACOS9)`) and verifies `WTF::String`, `WTF::URL`, `WTF::RunLoop`, `WTF::Lock`.
- **Stage 2 (`jsc_probe`):** Compiles `Source/JavaScriptCore` (`ENABLE_C_LOOP=ON`, `ENABLE_JIT=OFF`) with big-endian ICU data and runs ES2023+ self-tests & benchmarks on Mac OS 9.
- **Stage 3 (`webcore_probe`):** Compiles `Source/WebCore` with Cairo software painting into QuickDraw `GWorld` + Open Transport / Mbed TLS networking + Milla's `AuBL` ad blocker.
- **Stage 4 (`Chromilla`):** Wires `WebCore`/`WebKitLegacy` into Milla's Classic Mac OS 9 browser chrome and QuickTime 6 H.264/Opus streaming.
