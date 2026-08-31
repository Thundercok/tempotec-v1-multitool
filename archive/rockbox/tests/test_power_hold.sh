#!/bin/sh
# Build and run the host test for the V1 power-hold filter.
# The filter's source is in work/rockbox (rockbox/apply.sh puts it there).
set -eu
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
SRC="$ROOT/work/rockbox/firmware/target/hosted/hiby/tempotecv1"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
# -m32 is not available on arm64 macOS; long is 64-bit here, so the wrap
# test uses an explicit 32-bit value and the filter must not depend on it.
cc -std=c99 -Wall -Wextra -Werror -DPOWER_HOLD_TEST -I"$SRC" \
   -o "$OUT/t" "$ROOT/archive/rockbox/tests/test_power_hold.c" "$SRC/power-hold.c"
"$OUT/t"
