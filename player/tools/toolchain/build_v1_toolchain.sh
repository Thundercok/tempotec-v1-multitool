#!/bin/sh
# Build a mipsel-linux-gnu cross toolchain whose sysroot holds glibc 2.22
# (the V1's) and alsa-lib, for `make device`. Linux host (Ubuntu 24.04 tested,
# x86_64), runs as a normal user; needs these packages:
#   build-essential gawk bison flex texinfo m4 autoconf automake libtool
#   libgmp-dev libmpfr-dev libmpc-dev binutils-mipsel-linux-gnu git
#
#   sh tools/toolchain/build_v1_toolchain.sh SRC PREFIX
#
# SRC holds the sources as checked out by fetch_sources.sh: gcc-9.5.0,
# glibc-2.22, linux-4.4.94, alsa-lib-1.0.26. PREFIX gets bin/ and sysroot/.
# Re-running skips steps that already finished (stamps in PREFIX/.stamps).
#
# ABI: o32, hard-float, FP32, -march=mips32r2. The Rockbox toolchain whose
# player builds ran on the V1 (2026-12-09/10) is a default mipsel-linux-gnu
# gcc, which is also hard-float FP32 (docs/build.md).
set -eu
[ $# -eq 2 ] || { echo "usage: $0 SRC PREFIX" >&2; exit 2; }
SRC=$(cd "$1" && pwd)
mkdir -p "$2"
PREFIX=$(cd "$2" && pwd)
TARGET=mipsel-linux-gnu
SYSROOT=$PREFIX/sysroot
# BUILD must be case-sensitive: glibc writes both foo.os and foo.oS (a macOS
# bind mount merges them and libc_pic.a loses open, close, errno ...).
BUILD=${BUILD:-$PREFIX/build}
STAMPS=$PREFIX/.stamps
JOBS=${JOBS:-$(nproc)}
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$SYSROOT" "$BUILD" "$STAMPS" "$PREFIX/bin" "$PREFIX/$TARGET/bin"

for d in gcc-9.5.0 glibc-2.22 linux-4.4.94 alsa-lib-1.0.26 binutils-2.26; do
    [ -d "$SRC/$d" ] || { echo "missing $SRC/$d" >&2; exit 2; }
done

step() { [ -f "$STAMPS/$1" ]; }
done_step() { touch "$STAMPS/$1"; echo "== $1 done"; }
log() { echo "== $1 (log: $BUILD/$1.log)"; }
fail() { echo "== $1 FAILED, last lines of $BUILD/$1.log:" >&2; tail -n 20 "$BUILD/$1.log" >&2; exit 1; }

# Binutils 2.26 built here, not the host's 2.42: glibc 2.22's ld.so does not
# link with the newer ld (undefined __open, rtld_errno, ... in librtld).
# --with-sysroot: ld then finds a library's own DT_NEEDED (libasound.so ->
# libm, libdl, libpthread) in the sysroot; without it the link fails.
if ! step binutils; then
    log binutils
    # Drop links to host binutils so make install does not write through them.
    find "$PREFIX/bin" "$PREFIX/$TARGET/bin" -type l -delete
    rm -rf "$BUILD/binutils" && mkdir -p "$BUILD/binutils" && cd "$BUILD/binutils"
    { "$SRC/binutils-2.26/configure" --target=$TARGET --prefix="$PREFIX" \
        --with-sysroot="$SYSROOT" --disable-nls --disable-werror --disable-gdb --disable-sim --disable-gprof \
      && make -j"$JOBS" && make install; } >"$BUILD/binutils.log" 2>&1 || fail binutils
    done_step binutils
fi
export PATH="$PREFIX/bin:$PATH"
# gcc looks for binutils unprefixed, in its tooldir.
for t in as ld ar ranlib nm objcopy objdump strip readelf; do
    ln -sf "$PREFIX/bin/$TARGET-$t" "$PREFIX/$TARGET/bin/$t"
done

GCC_OPTS="--target=$TARGET --prefix=$PREFIX --with-sysroot=$SYSROOT \
  --with-arch=mips32r2 --with-abi=32 --with-float=hard \
  --disable-nls --disable-multilib --disable-libsanitizer --disable-libssp \
  --disable-libquadmath --disable-libgomp --disable-libitm --disable-libatomic"

if ! step linux-headers; then
    log linux-headers
    rm -rf "$BUILD/linux" && mkdir -p "$BUILD/linux"
    make -C "$SRC/linux-4.4.94" O="$BUILD/linux" ARCH=mips \
        INSTALL_HDR_PATH="$SYSROOT/usr" headers_install >"$BUILD/linux-headers.log" 2>&1 || fail linux-headers
    done_step linux-headers
fi

if ! step gcc-stage1; then
    log gcc-stage1
    rm -rf "$BUILD/gcc1" && mkdir -p "$BUILD/gcc1" && cd "$BUILD/gcc1"
    { "$SRC/gcc-9.5.0/configure" $GCC_OPTS --enable-languages=c \
        --without-headers --with-newlib --disable-shared --disable-threads \
        --disable-decimal-float \
      && make -j"$JOBS" all-gcc all-target-libgcc \
      && make install-gcc install-target-libgcc; } >"$BUILD/gcc-stage1.log" 2>&1 || fail gcc-stage1
    done_step gcc-stage1
fi

if ! step glibc; then
    log glibc
    rm -rf "$BUILD/glibc" && mkdir -p "$BUILD/glibc" && cd "$BUILD/glibc"
    # glibc 2.22 predates gcc 9: no -Werror, -fcommon (gcc 10+ habit, harmless
    # here), no manual (texinfo 7 crashes on it), and the fixes for newer binutils in glibc-2.22-fixes.patch.
    if [ -s "$here/glibc-2.22-fixes.patch" ] && [ ! -f "$SRC/glibc-2.22/.v1-patched" ]; then
        (cd "$SRC/glibc-2.22" && patch -p1 <"$here/glibc-2.22-fixes.patch") && touch "$SRC/glibc-2.22/.v1-patched"
    fi
    { CC="$TARGET-gcc" CFLAGS="-O2 -fcommon -U_FORTIFY_SOURCE" \
      "$SRC/glibc-2.22/configure" --prefix=/usr --host=$TARGET \
        --build="$(gcc -dumpmachine)" --with-headers="$SYSROOT/usr/include" \
        --enable-kernel=3.2 --disable-werror --disable-profile \
        --without-selinux --without-gd libc_cv_ssp=no libc_cv_ssp_strong=no \
      && make -j"$JOBS" MAKEINFO=: \
      && make install install_root="$SYSROOT" MAKEINFO=:; } >"$BUILD/glibc.log" 2>&1 || fail glibc
    done_step glibc
fi

if ! step gcc-stage2; then
    log gcc-stage2
    rm -rf "$BUILD/gcc2" && mkdir -p "$BUILD/gcc2" && cd "$BUILD/gcc2"
    { "$SRC/gcc-9.5.0/configure" $GCC_OPTS --enable-languages=c \
        --enable-shared --enable-threads=posix \
      && make -j"$JOBS" && make install; } >"$BUILD/gcc-stage2.log" 2>&1 || fail gcc-stage2
    done_step gcc-stage2
fi

if ! step alsa-lib; then
    log alsa-lib
    rm -rf "$BUILD/alsa" && cp -a "$SRC/alsa-lib-1.0.26" "$BUILD/alsa" && cd "$BUILD/alsa"
    { [ -x configure ] || autoreconf -fi; } >"$BUILD/alsa-lib.log" 2>&1 || fail alsa-lib
    # alsa-lib 1.0.26 relies on gnu89 "extern inline" in its atomics header.
    { CC="$TARGET-gcc" CFLAGS="-O2 -fgnu89-inline" ./configure --host=$TARGET --prefix=/usr \
        --disable-python \
      && make -j"$JOBS" && make install DESTDIR="$SYSROOT"; } >>"$BUILD/alsa-lib.log" 2>&1 || fail alsa-lib
    # libtool archives point at /usr/lib on the build host; the linker does not need them.
    rm -f "$SYSROOT"/usr/lib/libasound.la
    done_step alsa-lib
fi

echo "CC=$PREFIX/bin/$TARGET-gcc"
"$PREFIX/bin/$TARGET-gcc" --version | head -n 1
ls -l "$SYSROOT"/lib/ld-2.22.so "$SYSROOT"/lib/libc-2.22.so "$SYSROOT"/usr/lib/libasound.so*
