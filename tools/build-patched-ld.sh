#!/usr/bin/env bash
# Build patched Retro68 PowerPC XCOFF ld (4-byte midpoint branch trampolines
# for >32 MB .text executables like WebKit WebCore on Classic Mac OS 9)
# without rebuilding GCC 16.1.0 (~40s on 4 cores, cached separately in CI).
set -euo pipefail

COMMIT="a4a389c41e90b1095a40ccf13f28678b6cfbba86"
URL="https://github.com/autc04/Retro68.git"

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PREFIX="${RETRO68:-$HOME/.local/opt/retro68}"
OUT_DIR="${RETRO68_PATCHED_LD_DIR:-$HOME/.local/opt/retro68-ld-patched}"
PATCH_DIR="$ROOT/patches/retro68"

if [ -x "$OUT_DIR/ld" ]; then
    echo "patched-ld: using cached $OUT_DIR/ld"
    exit 0
fi

WORK="/tmp/retro68-ld-build"
rm -rf "$WORK"
mkdir -p "$WORK/src" "$WORK/build" "$OUT_DIR"

echo "patched-ld: fetching Retro68 $COMMIT (shallow, no submodules)..."
git init -q "$WORK/src"
git -C "$WORK/src" fetch -q --depth 1 "$URL" "$COMMIT"
git -C "$WORK/src" checkout -q FETCH_HEAD

for PATCH in "$PATCH_DIR"/*.patch; do
    echo "patched-ld: applying $PATCH..."
    git -C "$WORK/src" apply --check "$PATCH"
    git -C "$WORK/src" apply "$PATCH"
done

JOBS="$(nproc 2>/dev/null || sysctl -n hw.activecpu 2>/dev/null || echo 4)"
echo "patched-ld: configuring & building binutils all-ld (-j$JOBS)..."
cd "$WORK/build"
"$WORK/src/binutils/configure" \
    --disable-plugins \
    --target=powerpc-apple-macos \
    --prefix="$PREFIX" \
    --disable-doc \
    --disable-werror \
    --disable-gprof \
    --disable-gprofng \
    --disable-gold \
    --disable-gdb \
    --disable-sim \
    --disable-nls \
    MAKEINFO=missing >/tmp/patched-ld-configure.log 2>&1 || {
        tail -n 60 /tmp/patched-ld-configure.log
        exit 1
    }

make -j"$JOBS" all-ld >/tmp/patched-ld-build.log 2>&1 || {
    tail -n 80 /tmp/patched-ld-build.log
    exit 1
}

cp "$WORK/build/ld/ld-new" "$OUT_DIR/ld"
chmod +x "$OUT_DIR/ld"
ls -lh "$OUT_DIR/ld"
"$OUT_DIR/ld" --version | head -n 2
rm -rf "$WORK"
echo "patched-ld: installed $OUT_DIR/ld"
