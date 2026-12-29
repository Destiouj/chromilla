# Chromilla

A staged native port of **WebKit (WTF + JavaScriptCore CLoop + WebCore Cairo + WebKitLegacy)** to **Classic Mac OS 9 (32-bit Big-Endian PowerPC PEF)**, built with Retro68 (GCC 16.1.0, C++20) and Milla's Classic Mac OS 9 Toolbox / Open Transport / QuickTime 6 shell.

> Inspired by [Venetium-iOS](https://github.com/Destiouj/Venetium-iOS) (Chromium 150 staged probe-first port to iOS 5–10), [Milla](https://github.com/Destiouj/milla-v) (native Mac OS 9 browser & Retro68 pipeline), and **Wayfarer** (proving modern WebKit runs on 32-bit Big-Endian PowerPC G4).

## Architecture & Milestones

See [docs/PORTING-MACOS9.md](docs/PORTING-MACOS9.md) for full technical notes.

- [x] **Stage 0 — Toolchain, `compat/os9`, & `ChromillaProbe`:** Retro68 GCC 16.1.0 C++20 CI pipeline, Classic Mac OS 9 POSIX/TempMem `mmap`/`ThreadsLib` `pthread`/`clock_gettime`/`getentropy` shim, and a Mac OS 9 PEF C++20 probe app.
- [ ] **Stage 1 — WebKit `WTF` (`libWTF.a` + `wtf_probe`):** Port `Source/WTF` from WebKitGTK 2.44.4 with `USE_SYSTEM_MALLOC=1`, `OS(MACOS9)` `RunLoop` (`WaitNextEvent`), `OSAllocator` (`TempNewHandle`), and `ThreadingOS9`.
- [ ] **Stage 2 — `JavaScriptCore` (`ENABLE_C_LOOP=ON`, `ENABLE_JIT=OFF`) + `jsc_probe`:** Portable C++20 LLInt CLoop interpreter running ES2023+ on PPC32 Big-Endian with zero assembly and big-endian ICU data.
- [ ] **Stage 3 — `WebCore` (HTML/CSS/DOM/Layout) + Cairo software rasterizer → QuickDraw `GWorld` + Open Transport / Mbed TLS + Milla AuBL blocker.**
- [ ] **Stage 4 — `WebKitLegacy` + Milla Classic Mac OS 9 shell (tabs, menus, Appearance Manager, QuickTime 6 H.264/Opus streaming, `.hqx`/`.sea.bin`).**

## Building

```bash
# 1. Build Retro68 PowerPC toolchain (once, cached in ~/.local/opt/retro68)
toolchain/build.sh

# 2. Build ChromillaProbe for Mac OS 9 (PPC32 PEF -> .bin & .dsk)
./build.sh ppc
```
