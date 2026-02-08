#!/bin/sh
# Build and run the host test for the V1 multi-touch protocol A reader.
# Its source is in work/rockbox (rockbox/apply.sh puts it there).
# macOS has no <linux/input.h>, so tests/include supplies the few constants.
set -eu
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
SRC="$ROOT/work/rockbox/firmware/target/hosted/hiby/tempotecv1"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
INC=""
[ -e /usr/include/linux/input.h ] || INC="-I$ROOT/archive/rockbox/tests/include"
cc -std=c99 -Wall -Wextra -Werror $INC -I"$SRC" \
   -o "$OUT/t" "$ROOT/archive/rockbox/tests/test_touch_mta.c" "$SRC/touch-mta.c"
"$OUT/t"
