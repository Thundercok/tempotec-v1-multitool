#!/bin/sh
# Build wlmon for the V1 (mipsel, o32, mips32r2, glibc-free static).
# Needs Homebrew LLVM clang and lld. Output: $1 (default /tmp/wlmon).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${1:-/tmp/wlmon}
CLANG=${CLANG:-/opt/homebrew/opt/llvm/bin/clang}
LLD=${LLD:-/opt/homebrew/bin/ld.lld}
"$CLANG" --target=mipsel-linux-gnu -march=mips32r2 -mabi=32 -mfloat-abi=hard \
  -mno-abicalls -mno-gpopt -fno-pic -O2 -ffreestanding -fno-stack-protector -fno-builtin -Wall \
  -c "$here/wlmon.c" -o "$out.o"
"$LLD" -m elf32ltsmip -static -e _start -o "$out" "$out.o"
rm -f "$out.o"
echo "built $out"
