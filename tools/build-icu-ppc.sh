#!/bin/sh
# Cross-compile ICU4C 74.2 static libraries (libicuuc.a, libicui18n.a,
# stub libicudata.a + external big-endian icudt74b.dat) for Classic Mac OS 9
# (powerpc-apple-macos via Retro68 GCC 16.1.0).
#
# Installs into ${ICU_PPC:-$HOME/.local/opt/icu-ppc}.
set -eu

ICU_VER="74.2"
ICU_TAG="release-74-2"
ICU_ARCHIVE="icu4c-74_2-src.tgz"
ICU_URL="https://github.com/unicode-org/icu/releases/download/${ICU_TAG}/${ICU_ARCHIVE}"

here=$(cd "$(dirname "$0")/.." && pwd)
. "$here/toolchain/find.sh"

prefix=${ICU_PPC:-$HOME/.local/opt/icu-ppc}
work=${ICU_WORK:-/tmp/chromilla-icu-build}
jobs=$(nproc 2>/dev/null || echo 4)

if [ -f "$prefix/REVISION" ] && [ "$(cat "$prefix/REVISION")" = "$ICU_VER" ]; then
    echo "icu-ppc: already built at $prefix ($ICU_VER)"
    exit 0
fi

mkdir -p "$work" "$prefix"
tarball="$work/$ICU_ARCHIVE"
if [ ! -f "$tarball" ]; then
    echo "icu-ppc: downloading $ICU_URL"
    curl -fL --retry 5 -o "$tarball.part" "$ICU_URL"
    mv "$tarball.part" "$tarball"
fi

if [ ! -d "$work/icu/source" ]; then
    tar -xzf "$tarball" -C "$work"
fi

# Apply Classic Mac OS 9 (32-bit newlib int32_t == long) patches idempotently
if [ -d "$here/patches/icu" ]; then
    for p in "$here/patches/icu/"*.patch; do
        [ -f "$p" ] || continue
        if ! patch -d "$work/icu" -p1 -R --dry-run -s < "$p" >/dev/null 2>&1; then
            echo "icu-ppc: applying $(basename "$p")"
            patch -d "$work/icu" -p1 < "$p"
        fi
    done
fi

# 1. Build minimal host ICU tools (icupkg, pkgdata, genrb, etc.)
if [ ! -f "$work/host/bin/icupkg" ]; then
    mkdir -p "$work/host/data/out/tmp"
    (
        cd "$work/host"
        "$work/icu/source/configure" \
            --disable-samples \
            --disable-tests \
            --disable-extras \
            --disable-icuio \
            --with-data-packaging=archive
        mkdir -p data/out/tmp data/out/build/icudt74l
        make -j"$jobs" || make -j1
    )
fi

# 2. Cross-compile static PPC32 BE ICU libraries using Retro68 GCC 16.1.0
# ICU 74.2 has no built-in mh-* fragment for powerpc-apple-macos; provide a
# static-friendly mh-unknown derived from mh-linux (no -fPIC / shared SONAME).
if [ ! -f "$work/icu/source/config/mh-unknown" ]; then
    cp "$work/icu/source/config/mh-linux" "$work/icu/source/config/mh-unknown"
fi
mkdir -p "$work/ppc/data/out/tmp"
export PATH="$RETRO68/bin:$PATH"
OS9_INC="$here/compat/os9/include"

COMMON_FLAGS="-O2 -I$OS9_INC -DU_STATIC_IMPLEMENTATION -DU_ENABLE_DYLOAD=0 -DU_HAVE_POPEN=0 -DU_HAVE_NL_LANGINFO_CODESET=0 -DU_HAVE_TZSET=0 -DU_HAVE_TZNAME=0 -DU_TIMEZONE=0 -DU_HAVE_STRTOD_L=0 -DU_HAVE_MMAP=0 -DU_HAVE_DIRENT_H=1 -DU_USING_ICU_NAMESPACE=1 -DU_CHARSET_IS_UTF8=1"

(
    cd "$work/ppc"
    "$work/icu/source/configure" \
        --host=powerpc-apple-macos \
        --with-cross-build="$work/host" \
        --prefix="$prefix" \
        --enable-static \
        --disable-shared \
        --disable-dyload \
        --disable-extras \
        --disable-icuio \
        --disable-layoutex \
        --disable-samples \
        --disable-tests \
        --disable-tools \
        --disable-threads \
        --with-data-packaging=archive \
        icu_cv_host_frag=mh-linux \
        CC="$RETRO68/bin/powerpc-apple-macos-gcc" \
        CXX="$RETRO68/bin/powerpc-apple-macos-g++" \
        AR="$RETRO68/bin/powerpc-apple-macos-ar" \
        RANLIB="$RETRO68/bin/powerpc-apple-macos-ranlib" \
        CFLAGS="$COMMON_FLAGS" \
        CXXFLAGS="$COMMON_FLAGS -std=gnu++17"
    mkdir -p lib bin data/out/tmp data/out/build/icudt74b
    # Build stubdata, common, and i18n (data is converted from host build via icupkg -tb below)
    make -j"$jobs" -C stubdata
    make -j"$jobs" -C common
    make -j"$jobs" -C i18n
    make -C stubdata install
    make -C common install
    make -C i18n install
    mkdir -p "$prefix/include/unicode"
    cp -f "$work/icu/source/common/unicode/"*.h "$prefix/include/unicode/"
    cp -f "$work/icu/source/i18n/unicode/"*.h "$prefix/include/unicode/"
)

# 3. Convert little-endian host icudt74l.dat -> big-endian icudt74b.dat for PPC32 Mac OS 9!
mkdir -p "$prefix/share/icu"
if [ -f "$work/host/data/out/icudt74l.dat" ]; then
    LD_LIBRARY_PATH="$work/host/lib:$work/host/stubdata" "$work/host/bin/icupkg" -tb \
        "$work/host/data/out/icudt74l.dat" \
        "$prefix/share/icu/icudt74b.dat"
fi

echo "$ICU_VER" > "$prefix/REVISION"
ls -lh "$prefix/lib/" "$prefix/share/icu/"
echo "icu-ppc: installed to $prefix"
