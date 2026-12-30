#!/bin/sh
# Build Chromilla for Mac OS 9 (PPC32 PEF via Retro68).
# Usage:
#   ./build.sh ppc
set -eu

here=$(cd "$(dirname "$0")" && pwd)
mode=${1:-ppc}

case "$mode" in
    ppc)
        . "$here/toolchain/find.sh"
        tc="$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake"
        if [ ! -f "$tc" ]; then
            echo "error: Retro68 PPC toolchain file not found at $tc" >&2
            echo "Run toolchain/build.sh first." >&2
            exit 1
        fi
        build_dir="$here/build/ppc"
        cmake -S "$here" -B "$build_dir" -G Ninja \
            -DCMAKE_TOOLCHAIN_FILE="$tc" \
            -DCMAKE_BUILD_TYPE=Release
        cmake --build "$build_dir"
        ls -lh "$build_dir/probe/"
        ;;
    jsc)
        shift || true
        . "$here/toolchain/find.sh"
        tc="$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake"
        if [ ! -f "$tc" ]; then
            echo "error: Retro68 PPC toolchain file not found at $tc" >&2
            exit 1
        fi
        build_dir="$here/build/ppc-jsc"
        CCACHE_ARGS=""
        if command -v ccache >/dev/null 2>&1; then
            CCACHE_ARGS="-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache"
        fi
        cmake -S "$here" -B "$build_dir" -G Ninja \
            -DCMAKE_TOOLCHAIN_FILE="$tc" \
            -DCMAKE_BUILD_TYPE=Release \
            -DCHROMILLA_BUILD_JSC=ON \
            $CCACHE_ARGS
        cmake --build "$build_dir" "$@"
        ls -lh "$build_dir/jsc/libJavaScriptCore.a" "$build_dir/jsc_probe/"
        ;;
    cairo)
        shift || true
        . "$here/toolchain/find.sh"
        tc="$RETRO68/powerpc-apple-macos/cmake/retroppc.toolchain.cmake"
        if [ ! -f "$tc" ]; then
            echo "error: Retro68 PPC toolchain file not found at $tc" >&2
            exit 1
        fi
        build_dir="$here/build/ppc-cairo"
        cmake -S "$here" -B "$build_dir" -G Ninja \
            -DCMAKE_TOOLCHAIN_FILE="$tc" \
            -DCMAKE_BUILD_TYPE=Release \
            -DCHROMILLA_BUILD_CAIRO_PROBE=ON
        cmake --build "$build_dir" "$@"
        ls -lh "$build_dir/cairo_probe/"
        ;;
    *)
        echo "usage: $0 [ppc|jsc|cairo]" >&2
        exit 2
        ;;
esac
