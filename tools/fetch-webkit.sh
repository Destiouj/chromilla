#!/bin/sh
# Fetch and verify the pinned WebKitGTK 2.44.4 source tarball into
# third_party/webkit/ for Stage 1+ builds.
set -eu

VER="2.44.4"
URL="https://webkitgtk.org/releases/webkitgtk-${VER}.tar.xz"
SHA256="2ce4ec1b78413035037aba8326b31ed72696626b7bea7bace5e46ac0d8cbe796"

here=$(cd "$(dirname "$0")/.." && pwd)
dest="$here/third_party/webkit"
tarball="$dest/webkitgtk-${VER}.tar.xz"
src="$dest/webkitgtk-${VER}"

mkdir -p "$dest"

if [ -d "$src/Source/WTF" ]; then
    echo "webkit: already unpacked at $src"
    exit 0
fi

if [ ! -f "$tarball" ]; then
    echo "webkit: downloading $URL"
    curl -fL --retry 5 -o "$tarball.part" "$URL"
    mv "$tarball.part" "$tarball"
fi

echo "$SHA256  $tarball" | sha256sum -c -
echo "webkit: unpacking $tarball"
tar -xJf "$tarball" -C "$dest"
echo "webkit: ready at $src"
