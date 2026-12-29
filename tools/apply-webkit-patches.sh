#!/bin/sh
# Apply patches/webkit/*.patch idempotently onto third_party/webkit/webkitgtk-2.44.4.
set -eu

here=$(cd "$(dirname "$0")/.." && pwd)
src="$here/third_party/webkit/webkitgtk-2.44.4"

if [ ! -d "$src/Source/WTF" ]; then
    echo "error: WebKit source not found at $src; run tools/fetch-webkit.sh first." >&2
    exit 1
fi

for p in "$here/patches/webkit/"*.patch; do
    [ -f "$p" ] || continue
    if ! patch -d "$src" -p1 -R --dry-run -s < "$p" >/dev/null 2>&1; then
        echo "webkit-patch: applying $(basename "$p")"
        patch -d "$src" -p1 < "$p"
    else
        echo "webkit-patch: already applied $(basename "$p")"
    fi
done
