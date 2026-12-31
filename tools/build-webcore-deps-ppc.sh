#!/bin/sh
# Stage 3A: Cross-compile WebCore graphics, font, image, XML, SQLite, and TLS
# static libraries for Classic Mac OS 9 (powerpc-apple-macos via Retro68 GCC 16.1.0).
#
# Libraries built into ${WEBCORE_DEPS_PPC:-$HOME/.local/opt/webcore-deps-ppc}:
#   zlib 1.3.1, libpng 1.6.43, libjpeg-turbo 3.0.3, libwebp 1.4.0,
#   FreeType 2.13.2, HarfBuzz 8.5.0, pixman 0.43.4, Cairo 1.18.0,
#   libxml2 2.12.7, SQLite 3.46.0, Mbed TLS 3.6.0.
set -eu

DEPS_REV="stage3a-r1"

here=$(cd "$(dirname "$0")/.." && pwd)
. "$here/toolchain/find.sh"

prefix=${WEBCORE_DEPS_PPC:-$HOME/.local/opt/webcore-deps-ppc}
icu_prefix=${ICU_PPC:-$HOME/.local/opt/icu-ppc}
work=${WEBCORE_DEPS_WORK:-/tmp/chromilla-webcore-deps}
jobs=$(nproc 2>/dev/null || echo 4)

if [ -f "$prefix/REVISION" ] && [ "$(cat "$prefix/REVISION")" = "$DEPS_REV" ]; then
    echo "webcore-deps-ppc: already built at $prefix ($DEPS_REV)"
    exit 0
fi

export PATH="$RETRO68/bin:$PATH"
OS9_INC="$here/compat/os9/include"

CC_PPC="$RETRO68/bin/powerpc-apple-macos-gcc"
CXX_PPC="$RETRO68/bin/powerpc-apple-macos-g++"
AR_PPC="$RETRO68/bin/powerpc-apple-macos-ar"
RANLIB_PPC="$RETRO68/bin/powerpc-apple-macos-ranlib"
STRIP_PPC="$RETRO68/bin/powerpc-apple-macos-strip"

BASE_CFLAGS="-O2 -I$OS9_INC -I$prefix/include"
BASE_CXXFLAGS="-O2 -I$OS9_INC -I$prefix/include"

export PKG_CONFIG_LIBDIR="$prefix/lib/pkgconfig:$prefix/share/pkgconfig:$icu_prefix/lib/pkgconfig"
export PKG_CONFIG_PATH="$PKG_CONFIG_LIBDIR"
export PKG_CONFIG_SYSROOT_DIR=""
export CMAKE_POLICY_VERSION_MINIMUM="3.5"

mkdir -p "$work/src" "$work/build" "$prefix/lib/pkgconfig" "$prefix/include" "$prefix/share/fonts"

# Generate shared CMake toolchain file for static PPC32 cross-compilation
CMAKE_TC="$work/ppc-static.cmake"
cat > "$CMAKE_TC" <<EOF
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR powerpc)
set(CMAKE_C_COMPILER "$CC_PPC")
set(CMAKE_CXX_COMPILER "$CXX_PPC")
set(CMAKE_AR "$AR_PPC" CACHE FILEPATH "" FORCE)
set(CMAKE_RANLIB "$RANLIB_PPC" CACHE FILEPATH "" FORCE)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_C_FLAGS_INIT "$BASE_CFLAGS")
set(CMAKE_CXX_FLAGS_INIT "$BASE_CXXFLAGS")
set(CMAKE_FIND_ROOT_PATH "$prefix" "$icu_prefix")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(CMAKE_PREFIX_PATH "$prefix;$icu_prefix")
set(CMAKE_POSITION_INDEPENDENT_CODE OFF CACHE BOOL "" FORCE)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5 CACHE STRING "" FORCE)
EOF

# Generate shared Meson cross-file for pixman & cairo
MESON_CROSS="$work/ppc-meson.ini"
cat > "$MESON_CROSS" <<EOF
[binaries]
c = '$CC_PPC'
cpp = '$CXX_PPC'
ar = '$AR_PPC'
strip = '$STRIP_PPC'
pkg-config = 'pkg-config'

[built-in options]
c_args = ['-O2', '-I$OS9_INC', '-I$prefix/include', '-DCAIRO_NO_MUTEX=1', '-DHAVE_CTIME_R=1', '-Wno-incompatible-pointer-types']
cpp_args = ['-O2', '-I$OS9_INC', '-I$prefix/include', '-DCAIRO_NO_MUTEX=1']
c_link_args = ['-L$prefix/lib']
cpp_link_args = ['-L$prefix/lib']
default_library = 'static'
b_staticpic = false

[host_machine]
system = 'none'
cpu_family = 'ppc'
cpu = 'ppc'
endian = 'big'
EOF

fetch() {
    url="$1"
    out="$work/src/$2"
    if [ ! -f "$out" ]; then
        echo "webcore-deps-ppc: downloading $2"
        curl -fL --retry 5 -o "$out.part" "$url"
        mv "$out.part" "$out"
    fi
}

# 1. zlib 1.3.1
if [ ! -f "$prefix/lib/libz.a" ]; then
    echo "=== [1/11] zlib 1.3.1 ==="
    fetch "https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz" "zlib-1.3.1.tar.gz"
    rm -rf "$work/build/zlib-1.3.1"
    tar -xzf "$work/src/zlib-1.3.1.tar.gz" -C "$work/build"
    (
        cd "$work/build/zlib-1.3.1"
        CC="$CC_PPC" AR="$AR_PPC" RANLIB="$RANLIB_PPC" CFLAGS="$BASE_CFLAGS" \
            ./configure --static --prefix="$prefix"
        make -j"$jobs" libz.a
        make install
    )
fi

# 2. libpng 1.6.43
if [ ! -f "$prefix/lib/libpng16.a" ]; then
    echo "=== [2/11] libpng 1.6.43 ==="
    fetch "https://github.com/pnggroup/libpng/archive/refs/tags/v1.6.43.tar.gz" "libpng-1.6.43.tar.gz"
    rm -rf "$work/build/libpng-1.6.43" "$work/build/libpng-obj"
    tar -xzf "$work/src/libpng-1.6.43.tar.gz" -C "$work/build"
    cmake -S "$work/build/libpng-1.6.43" -B "$work/build/libpng-obj" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="$CMAKE_TC" \
        -DCMAKE_INSTALL_PREFIX="$prefix" \
        -DCMAKE_BUILD_TYPE=Release \
        -DPNG_SHARED=OFF \
        -DPNG_STATIC=ON \
        -DPNG_TESTS=OFF \
        -DPNG_TOOLS=OFF \
        -DPNG_HARDWARE_OPTIMIZATIONS=OFF \
        -DZLIB_INCLUDE_DIR="$prefix/include" \
        -DZLIB_LIBRARY="$prefix/lib/libz.a"
    cmake --build "$work/build/libpng-obj" -j"$jobs"
    cmake --install "$work/build/libpng-obj"
    if [ ! -f "$prefix/lib/libpng16.a" ] && [ -f "$prefix/lib/libpng.a" ]; then
        cp -f "$prefix/lib/libpng.a" "$prefix/lib/libpng16.a"
    fi
fi

# 3. libjpeg-turbo 3.0.3
if [ ! -f "$prefix/lib/libjpeg.a" ]; then
    echo "=== [3/11] libjpeg-turbo 3.0.3 ==="
    fetch "https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/3.0.3/libjpeg-turbo-3.0.3.tar.gz" "libjpeg-turbo-3.0.3.tar.gz"
    rm -rf "$work/build/libjpeg-turbo-3.0.3" "$work/build/libjpeg-obj"
    tar -xzf "$work/src/libjpeg-turbo-3.0.3.tar.gz" -C "$work/build"
    cmake -S "$work/build/libjpeg-turbo-3.0.3" -B "$work/build/libjpeg-obj" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="$CMAKE_TC" \
        -DCMAKE_INSTALL_PREFIX="$prefix" \
        -DCMAKE_BUILD_TYPE=Release \
        -DENABLE_SHARED=OFF \
        -DENABLE_STATIC=ON \
        -DWITH_SIMD=OFF \
        -DWITH_TURBOJPEG=OFF \
        -DWITH_JAVA=OFF
    cmake --build "$work/build/libjpeg-obj" -j"$jobs"
    cmake --install "$work/build/libjpeg-obj"
fi

# 4. libwebp 1.4.0
if [ ! -f "$prefix/lib/libwebp.a" ]; then
    echo "=== [4/11] libwebp 1.4.0 ==="
    fetch "https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.4.0.tar.gz" "libwebp-1.4.0.tar.gz"
    rm -rf "$work/build/libwebp-1.4.0" "$work/build/libwebp-obj"
    tar -xzf "$work/src/libwebp-1.4.0.tar.gz" -C "$work/build"
    cmake -S "$work/build/libwebp-1.4.0" -B "$work/build/libwebp-obj" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="$CMAKE_TC" \
        -DCMAKE_INSTALL_PREFIX="$prefix" \
        -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_SHARED_LIBS=OFF \
        -DWEBP_BUILD_ANIM_UTILS=OFF \
        -DWEBP_BUILD_CWEBP=OFF \
        -DWEBP_BUILD_DWEBP=OFF \
        -DWEBP_BUILD_GIF2WEBP=OFF \
        -DWEBP_BUILD_IMG2WEBP=OFF \
        -DWEBP_BUILD_VWEBP=OFF \
        -DWEBP_BUILD_WEBPINFO=OFF \
        -DWEBP_BUILD_LIBWEBPMUX=ON \
        -DWEBP_BUILD_WEBPMUX=OFF \
        -DWEBP_BUILD_EXTRAS=OFF \
        -DWEBP_USE_THREAD=OFF \
        -DWEBP_ENABLE_SIMD=OFF
    cmake --build "$work/build/libwebp-obj" -j"$jobs"
    cmake --install "$work/build/libwebp-obj"
fi

# 5. FreeType 2.13.2
if [ ! -f "$prefix/lib/libfreetype.a" ]; then
    echo "=== [5/11] FreeType 2.13.2 ==="
    fetch "https://download.savannah.gnu.org/releases/freetype/freetype-2.13.2.tar.xz" "freetype-2.13.2.tar.xz"
    rm -rf "$work/build/freetype-2.13.2" "$work/build/freetype-obj"
    tar -xJf "$work/src/freetype-2.13.2.tar.xz" -C "$work/build"
    cmake -S "$work/build/freetype-2.13.2" -B "$work/build/freetype-obj" -G Ninja \
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
        -DCMAKE_TOOLCHAIN_FILE="$CMAKE_TC" \
        -DCMAKE_INSTALL_PREFIX="$prefix" \
        -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_SHARED_LIBS=OFF \
        -DFT_DISABLE_HARFBUZZ=ON \
        -DFT_DISABLE_BZIP2=ON \
        -DFT_DISABLE_BROTLI=ON \
        -DFT_REQUIRE_ZLIB=ON \
        -DFT_REQUIRE_PNG=ON \
        -DZLIB_INCLUDE_DIR="$prefix/include" \
        -DZLIB_LIBRARY="$prefix/lib/libz.a" \
        -DPNG_PNG_INCLUDE_DIR="$prefix/include" \
        -DPNG_LIBRARY="$prefix/lib/libpng16.a"
    cmake --build "$work/build/freetype-obj" -j"$jobs"
    cmake --install "$work/build/freetype-obj"
fi

# 6. HarfBuzz 8.5.0
if [ ! -f "$prefix/lib/libharfbuzz.a" ]; then
    echo "=== [6/11] HarfBuzz 8.5.0 ==="
    fetch "https://github.com/harfbuzz/harfbuzz/releases/download/8.5.0/harfbuzz-8.5.0.tar.xz" "harfbuzz-8.5.0.tar.xz"
    rm -rf "$work/build/harfbuzz-8.5.0" "$work/build/harfbuzz-obj"
    tar -xJf "$work/src/harfbuzz-8.5.0.tar.xz" -C "$work/build"
    cmake -S "$work/build/harfbuzz-8.5.0" -B "$work/build/harfbuzz-obj" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="$CMAKE_TC" \
        -DCMAKE_INSTALL_PREFIX="$prefix" \
        -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_SHARED_LIBS=OFF \
        -DHB_HAVE_FREETYPE=ON \
        -DHB_HAVE_ICU=OFF \
        -DHB_HAVE_GLIB=OFF \
        -DHB_HAVE_GOBJECT=OFF \
        -DHB_BUILD_SUBSET=OFF \
        -DHB_BUILD_UTILS=OFF \
        -DHB_BUILD_TESTS=OFF \
        -DFREETYPE_INCLUDE_DIRS="$prefix/include/freetype2" \
        -DFREETYPE_LIBRARY="$prefix/lib/libfreetype.a"
    cmake --build "$work/build/harfbuzz-obj" -j"$jobs"
    cmake --install "$work/build/harfbuzz-obj"
fi

# 7. pixman 0.43.4
if [ ! -f "$prefix/lib/libpixman-1.a" ]; then
    echo "=== [7/11] pixman 0.43.4 ==="
    fetch "https://www.cairographics.org/releases/pixman-0.43.4.tar.gz" "pixman-0.43.4.tar.gz"
    rm -rf "$work/build/pixman-0.43.4" "$work/build/pixman-obj"
    tar -xzf "$work/src/pixman-0.43.4.tar.gz" -C "$work/build"
    meson setup "$work/build/pixman-obj" "$work/build/pixman-0.43.4" \
        --cross-file "$MESON_CROSS" \
        --prefix "$prefix" \
        --libdir lib \
        --buildtype release \
        -Ddefault_library=static \
        -Dtests=disabled \
        -Ddemos=disabled \
        -Dgtk=disabled \
        -Dlibpng=disabled \
        -Dvmx=disabled \
        -Dopenmp=disabled \
        -Dloongson-mmi=disabled \
        -Dmmx=disabled \
        -Dsse2=disabled \
        -Dssse3=disabled \
        -Darm-simd=disabled \
        -Dneon=disabled \
        -Da64-neon=disabled \
        -Dmips-dspr2=disabled \
        -Dgnu-inline-asm=disabled
    ninja -C "$work/build/pixman-obj" -j"$jobs"
    ninja -C "$work/build/pixman-obj" install
fi

# 8. Cairo 1.18.0
if [ ! -f "$prefix/lib/libcairo.a" ]; then
    echo "=== [8/11] Cairo 1.18.0 ==="
    fetch "https://www.cairographics.org/releases/cairo-1.18.0.tar.xz" "cairo-1.18.0.tar.xz"
    rm -rf "$work/build/cairo-1.18.0" "$work/build/cairo-obj"
    tar -xJf "$work/src/cairo-1.18.0.tar.xz" -C "$work/build"
    meson setup "$work/build/cairo-obj" "$work/build/cairo-1.18.0" \
        --cross-file "$MESON_CROSS" \
        --prefix "$prefix" \
        --libdir lib \
        --buildtype release \
        -Ddefault_library=static \
        -Dfontconfig=disabled \
        -Dfreetype=enabled \
        -Dpng=enabled \
        -Dzlib=enabled \
        -Dxcb=disabled \
        -Dxlib=disabled \
        -Dxlib-xcb=disabled \
        -Dquartz=disabled \
        -Dglib=disabled \
        -Dspectre=disabled \
        -Dsymbol-lookup=disabled \
        -Dtests=disabled \
        -Dtee=disabled \
        -Ddwrite=disabled
    ninja -C "$work/build/cairo-obj" -j"$jobs" src/libcairo.a
    mkdir -p "$prefix/include/cairo" "$prefix/lib/pkgconfig"
    cp -f "$work/build/cairo-obj/src/libcairo.a" "$prefix/lib/libcairo.a"
    cp -f "$work/build/cairo-1.18.0/src/cairo.h" \
          "$work/build/cairo-1.18.0/src/cairo-deprecated.h" \
          "$work/build/cairo-1.18.0/src/cairo-ft.h" \
          "$work/build/cairo-1.18.0/src/cairo-pdf.h" \
          "$work/build/cairo-1.18.0/src/cairo-ps.h" \
          "$work/build/cairo-1.18.0/src/cairo-script.h" \
          "$work/build/cairo-1.18.0/src/cairo-svg.h" \
          "$work/build/cairo-1.18.0/src/cairo-version.h" \
          "$work/build/cairo-obj/src/cairo-features.h" \
          "$prefix/include/cairo/"
    cp -f "$work/build/cairo-obj/meson-private/cairo"*.pc "$prefix/lib/pkgconfig/" 2>/dev/null || true
fi

# 9. libxml2 2.12.7
if [ ! -f "$prefix/lib/libxml2.a" ]; then
    echo "=== [9/11] libxml2 2.12.7 ==="
    fetch "https://download.gnome.org/sources/libxml2/2.12/libxml2-2.12.7.tar.xz" "libxml2-2.12.7.tar.xz"
    rm -rf "$work/build/libxml2-2.12.7" "$work/build/libxml2-obj"
    tar -xJf "$work/src/libxml2-2.12.7.tar.xz" -C "$work/build"
    cmake -S "$work/build/libxml2-2.12.7" -B "$work/build/libxml2-obj" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="$CMAKE_TC" \
        -DCMAKE_INSTALL_PREFIX="$prefix" \
        -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_SHARED_LIBS=OFF \
        -DLIBXML2_WITH_PYTHON=OFF \
        -DLIBXML2_WITH_LZMA=OFF \
        -DLIBXML2_WITH_TESTS=OFF \
        -DLIBXML2_WITH_PROGRAMS=OFF \
        -DLIBXML2_WITH_THREADS=OFF \
        -DLIBXML2_WITH_MODULES=OFF \
        -DLIBXML2_WITH_ZLIB=ON \
        -DLIBXML2_WITH_ICU=OFF \
        -DLIBXML2_WITH_ICONV=OFF \
        -DLIBXML2_WITH_HTTP=OFF \
        -DLIBXML2_WITH_FTP=OFF \
        -DLIBXML2_WITH_HTML=ON \
        -DLIBXML2_WITH_XPATH=ON \
        -DLIBXML2_WITH_SAX1=ON \
        -DLIBXML2_WITH_OUTPUT=ON \
        -DLIBXML2_WITH_TREE=ON \
        -DLIBXML2_WITH_PUSH=ON \
        -DZLIB_INCLUDE_DIR="$prefix/include" \
        -DZLIB_LIBRARY="$prefix/lib/libz.a"
    cmake --build "$work/build/libxml2-obj" -j"$jobs"
    cmake --install "$work/build/libxml2-obj"
fi

# 10. SQLite 3.46.0 (amalgamation)
if [ ! -f "$prefix/lib/libsqlite3.a" ]; then
    echo "=== [10/11] SQLite 3.46.0 ==="
    fetch "https://www.sqlite.org/2024/sqlite-amalgamation-3460000.zip" "sqlite-amalgamation-3460000.zip"
    rm -rf "$work/build/sqlite-amalgamation-3460000"
    unzip -q "$work/src/sqlite-amalgamation-3460000.zip" -d "$work/build"
    (
        cd "$work/build/sqlite-amalgamation-3460000"
        cat > sqlite_cfg.h <<'SQLCFG'
#define HAVE_STDINT_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_UNISTD_H 1
#define HAVE_GMTIME_R 1
#define HAVE_LOCALTIME_R 1
#define HAVE_USLEEP 1
#define HAVE_NANOSLEEP 1
#define HAVE_FDATASYNC 0
#define HAVE_POSIX_FALLOCATE 0
#define HAVE_MREMAP 0
#define HAVE_STRERROR_R 0
#undef HAVE_FCHOWN
#undef HAVE_READLINK
#undef HAVE_LSTAT
#undef HAVE_UTIME
#undef HAVE_FCHMOD
#include <time.h>
int nanosleep(const struct timespec *req, struct timespec *rem);
SQLCFG
        # Classic Mac OS 9 has no POSIX dotlock utimes(); avoid macro-colliding with <sys/time.h>.
        sed -i 's/utimes(zLockFile, NULL);/(void)zLockFile;/' sqlite3.c
        "$CC_PPC" $BASE_CFLAGS -I. -c sqlite3.c -o sqlite3.o \
            -D_HAVE_SQLITE_CONFIG_H=1 \
            -DSQLITE_OS_UNIX=1 \
            -DSQLITE_THREADSAFE=0 \
            -DSQLITE_OMIT_LOAD_EXTENSION=1 \
            -DSQLITE_OMIT_WAL=1 \
            -DSQLITE_MAX_MMAP_SIZE=0 \
            -DSQLITE_TEMP_STORE=3 \
            -DSQLITE_DEFAULT_MEMSTATUS=0 \
            -DSQLITE_DISABLE_LFS=1 \
            -DSQLITE_ENABLE_LOCKING_STYLE=0 \
            -DSQLITE_NO_SYNC=1
        "$AR_PPC" rcs "$prefix/lib/libsqlite3.a" sqlite3.o
        "$RANLIB_PPC" "$prefix/lib/libsqlite3.a"
        cp -f sqlite3.h sqlite3ext.h "$prefix/include/"
    )
fi

# 11. Mbed TLS 3.6.0 (TLS 1.3 + X.509 + crypto, without POSIX net_sockets)
if [ ! -f "$prefix/lib/libmbedtls.a" ]; then
    echo "=== [11/11] Mbed TLS 3.6.0 ==="
    fetch "https://github.com/Mbed-TLS/mbedtls/releases/download/v3.6.0/mbedtls-3.6.0.tar.bz2" "mbedtls-3.6.0.tar.bz2"
    rm -rf "$work/build/mbedtls-3.6.0" "$work/build/mbedtls-obj"
    tar -xjf "$work/src/mbedtls-3.6.0.tar.bz2" -C "$work/build"
    python3 "$work/build/mbedtls-3.6.0/scripts/config.py" \
        -f "$work/build/mbedtls-3.6.0/include/mbedtls/mbedtls_config.h" \
        unset MBEDTLS_NET_C
    python3 "$work/build/mbedtls-3.6.0/scripts/config.py" \
        -f "$work/build/mbedtls-3.6.0/include/mbedtls/mbedtls_config.h" \
        unset MBEDTLS_TIMING_C
    python3 "$work/build/mbedtls-3.6.0/scripts/config.py" \
        -f "$work/build/mbedtls-3.6.0/include/mbedtls/mbedtls_config.h" \
        set MBEDTLS_NO_PLATFORM_ENTROPY
    python3 "$work/build/mbedtls-3.6.0/scripts/config.py" \
        -f "$work/build/mbedtls-3.6.0/include/mbedtls/mbedtls_config.h" \
        set MBEDTLS_PSA_CRYPTO_EXTERNAL_RNG
    python3 "$work/build/mbedtls-3.6.0/scripts/config.py" \
        -f "$work/build/mbedtls-3.6.0/include/mbedtls/mbedtls_config.h" \
        set MBEDTLS_SSL_PROTO_TLS1_3
    sed -i 's/inet_pton(AF_INET6, src, dst)/0/g; s/inet_pton(AF_INET, src, dst)/0/g' "$work/build/mbedtls-3.6.0/library/x509_crt.c"
    cmake -S "$work/build/mbedtls-3.6.0" -B "$work/build/mbedtls-obj" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="$CMAKE_TC" \
        -DCMAKE_INSTALL_PREFIX="$prefix" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_FLAGS="$BASE_CFLAGS -D_POSIX_C_SOURCE=200809L -D_POSIX_VERSION=200809L -include $OS9_INC/os9_compat.h" \
        -DENABLE_TESTING=OFF \
        -DENABLE_PROGRAMS=OFF \
        -DUSE_STATIC_MBEDTLS_LIBRARY=ON \
        -DUSE_SHARED_MBEDTLS_LIBRARY=OFF \
        -DMBEDTLS_FATAL_WARNINGS=OFF
    cmake --build "$work/build/mbedtls-obj" -j"$jobs"
    cmake --install "$work/build/mbedtls-obj"
fi

# Copy a clean open-source TrueType font (DejaVuSans.ttf) for FreeType+HarfBuzz+Cairo verification
if [ ! -f "$prefix/share/fonts/DejaVuSans.ttf" ]; then
    for candidate in \
        /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf \
        /usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf; do
        if [ -f "$candidate" ]; then
            cp -f "$candidate" "$prefix/share/fonts/DejaVuSans.ttf"
            break
        fi
    done
fi

echo "$DEPS_REV" > "$prefix/REVISION"
ls -lh "$prefix/lib/"*.a
echo "webcore-deps-ppc: installed to $prefix"
