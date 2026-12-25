#!/bin/sh
# Builds work/lm/lm.v1 for the V1 with the player's toolchain (~/x-tools/v1,
# image v1-toolchain) and checks the ELF file. Does not touch player/.
#   sh lm/build_v1.sh
#
# -ffp-contract=off -mno-madd4: no float madd.s. XBurst cores are known to get
# sequences of them wrong (Buildroot, arch/Config.in.mips, BR2_mips_xburst).
set -eu
REPO=$(cd "$(dirname "$0")/.." && pwd)
X=${X:-$HOME/x-tools}
mkdir -p "$REPO/work/lm"
docker run --rm --network none -v "$REPO":/repo:ro -v "$REPO/work/lm":/out -v "$X":/work:ro \
    -e PATH=/work/v1/bin:/usr/sbin:/usr/bin:/sbin:/bin v1-toolchain sh -euc '
    P=mipsel-linux-gnu-
    ${P}gcc -O2 -Wall -Wextra -std=gnu99 -D_FILE_OFFSET_BITS=64 \
        -ffp-contract=off -mno-madd4 -o /out/lm.v1 /repo/lm/lm_main.c /repo/lm/lm.c -lm
    ${P}readelf -h /out/lm.v1 | grep -E "Class|Data|Machine|Flags"
    ${P}readelf -A /out/lm.v1 | grep -E "ISA:|FP ABI"
    ${P}readelf -l /out/lm.v1 | grep interpreter
    ${P}readelf -d /out/lm.v1 | grep NEEDED
    max=$(${P}readelf -V /out/lm.v1 | grep -o "GLIBC_[0-9.]*" | sort -uV | tail -1)
    echo "highest symbol version: $max"
    [ "$(printf "%s\nGLIBC_2.22\n" "$max" | sort -V | tail -1)" = GLIBC_2.22 ]
    n=$(${P}objdump -d /out/lm.v1 | grep -cE "[[:space:]]n?m(add|sub)\.[sd]" || true)
    echo "float madd/msub instructions: $n"
    [ "$n" = 0 ]
    ls -l /out/lm.v1; sha256sum /out/lm.v1'
