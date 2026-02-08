#!/bin/sh
# Build and run the host test for the V1's asynchronous screen blanking.
# It includes work/rockbox's backlight-unix.c (rockbox/apply.sh puts it
# there); tests/stub-backlight supplies the few Rockbox headers it needs.
set -eu
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
SRC="$ROOT/work/rockbox/firmware/target/hosted"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
cc -std=gnu99 -Wall -Wextra -Werror -pthread \
   -I"$ROOT/archive/rockbox/tests/stub-backlight" -I"$SRC" \
   -o "$OUT/t" "$ROOT/archive/rockbox/tests/test_backlight_async.c"
"$OUT/t"
