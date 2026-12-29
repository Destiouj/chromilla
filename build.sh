#!/bin/sh
# Build Chromilla for Mac OS 9 (PPC32 PEF via Retro68).
# Usage:
#   ./build.sh ppc
set -eu

here=$(cd "$(dirname "$0")" && pwd)
mode=${1:-ppc}

case "$mode" in
    ppc)
        retro=$("$here/toolchain/find.sh")
        tc="$retro/powerpc-apple-macos/cmake/retroppc.toolchain.cmake"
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
    *)
        echo "usage: $0 [ppc]" >&2
        exit 2
        ;;
esac
