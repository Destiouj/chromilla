# Chromilla

A staged native port of **WebKit (WTF + JavaScriptCore CLoop + WebCore Cairo + WebKitLegacy)** to **Classic Mac OS 9 (32-bit Big-Endian PowerPC PEF)**, built with Retro68 (GCC 16.1.0, C++20) and Milla's Classic Mac OS 9 Toolbox / Open Transport / QuickTime 6 shell.

> Inspired by [Venetium-iOS](https://github.com/Destiouj/Venetium-iOS) (Chromium 150 staged probe-first port to iOS 5–10), [Milla](https://github.com/Destiouj/milla-v) (native Mac OS 9 browser & Retro68 pipeline), and **Wayfarer** (proving modern WebKit runs on 32-bit Big-Endian PowerPC G4).

## Architecture & Milestones

See [docs/PORTING-MACOS9.md](docs/PORTING-MACOS9.md) for full technical notes.

- [x] **Stage 0 — Toolchain, `compat/os9`, & `ChromillaProbe`:** Passed **9/9** on Classic Mac OS 9 (`192.168.1.35`, 435 MB TempMem free). Retro68 GCC 16.1.0 C++20 CI pipeline, Classic Mac OS 9 POSIX/TempMem `mmap`/`ThreadsLib` `pthread`/`clock_gettime`/`getentropy` shim, and Open Transport HTTP log server on `:8080`.
- [x] **Stage 1 — WebKit `WTF` (`libWTF.a` + `WTFProbe`):** Passed **9/9** on Classic Mac OS 9 (`192.168.1.35`). ICU4C 74.2 PPC32 BE (`icudt74b.dat` in TempMem) + WebKitGTK 2.44.4 `Source/WTF` (`USE_SYSTEM_MALLOC=1`, `OS(MACOS9)` `RunLoop`, `OSAllocator`, `ThreadingPOSIX`).
- [x] **Stage 2 — `JavaScriptCore` (`ENABLE_C_LOOP=ON`, `ENABLE_JIT=OFF`) + `JSCProbe`:** Passed on Classic Mac OS 9 (`v0.3.0-stage2`). Full ES2023+ (closures, private fields, BigInt, Yarr Unicode RegExp, `Intl`, `Proxy`/`Reflect`, `try`/`catch`/`RangeError` recovery, 20k cyclic GC stress).
- [x] **Stage 3A — Graphics & WebCore Support Libs (`zlib`, `libpng`, `libjpeg-turbo`, `libwebp`, `FreeType`, `HarfBuzz`, `pixman`, `Cairo`, `libxml2`, `sqlite3`, `mbedTLS`) + `CairoProbe`:** Passed **10/10** on Classic Mac OS 9 (`v0.4.0-stage3a`, zero-copy PPC32 BE ARGB32 → 32-bit QuickDraw `GWorld`, FreeType+HarfBuzz anti-aliased shaping, PNG/JPEG/WebP, libxml2, SQLite3, Mbed TLS 3.6).
- [x] **Stage 3B — `PAL` + `WebCore` (HTML5/CSS3/DOM/Layout/Canvas2D) + Cairo software rasterizer + `WebCoreProbe`:** Passed **9/9** on Classic Mac OS 9 (`v0.5.0-stage3b`). Full WebKitGTK 2.44.4 HTML5 parser, CSS3 Flexbox & Grid layout, FreeType+HarfBuzz text rendering, ES2023 inline `<script>` DOM mutation, `<canvas>` 2D, and `GraphicsContextCairo` → 32-bit QuickDraw `GWorld` (9,749 non-bg samples), enabled by Retro68 `ld` midpoint branch trampolines (`>32 MB .text`) and the weak `XTY_CM` `.bss` offset fix.
- [ ] **Stage 4 — Full Chromilla Browser Shell (Open Transport + Mbed TLS 3.6 HTTP/HTTPS networking, interactive mouse/keyboard/scrolling, Milla Classic Mac OS 9 Appearance Manager UI, tabs, menus, AuBL ad-blocker, QuickTime 6 H.264/Opus streaming, `.hqx`/`.sea.bin`).**

## Pulling Test Logs Over HTTP

Every probe (`ChromillaProbe`, `WTFProbe`, `JSCProbe`) runs a built-in Open Transport HTTP server on port `8080` (with CORS + `no-store` headers and `HEAD` support):

```bash
curl http://<mac-ip>:8080/        # Live auto-refreshing HTML log viewer
curl http://<mac-ip>:8080/log     # Plain-text log output (also /log.txt)
curl http://<mac-ip>:8080/status  # JSON {stage, passed, failed, done, log_bytes}
curl http://<mac-ip>:8080/quit    # Remote clean exit
```

## Building

```bash
# 1. Build Retro68 PowerPC toolchain (once, cached in ~/.local/opt/retro68)
toolchain/build.sh

# 2. Build ChromillaProbe for Mac OS 9 (PPC32 PEF -> .bin & .dsk)
./build.sh ppc
```
