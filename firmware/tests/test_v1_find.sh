#!/bin/sh
# Host tests for firmware/sync/v1-find.c: parse a made-up mDNS reply.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src=$here/../sync/v1-find.c
cc=${CC:-cc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
$cc -O2 -Wall -Wextra -std=gnu99 -DV1_FIND_PARSE_ONLY -c -o "$tmp/parse.o" "$src"
$cc -O2 -Wall -Wextra -std=gnu99 -o "$tmp/test_v1_find" "$here/test_v1_find.c" "$tmp/parse.o"
"$tmp/test_v1_find"
$cc -O2 -Wall -Wextra -std=gnu99 -o "$tmp/v1-find" "$src"
"$tmp/v1-find" 192.168.1.9 | grep -qx 192.168.1.9
# A saved reply, as --parse reads it.
python3 - "$tmp/reply" <<'PY'
import sys
pkt = bytes([
    0x00, 0x00, 0x84, 0x00, 0x00, 0x00, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00,
    0x03, ord('M'), ord('a'), ord('c'), 0x05, ord('l'), ord('o'), ord('c'), ord('a'), ord('l'), 0x00,
    0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x78,
    0x00, 0x04, 10, 0, 0, 8
])
open(sys.argv[1], "wb").write(pkt)
PY
"$tmp/v1-find" --parse "$tmp/reply" | grep -qx 10.0.0.8
echo "v1-find: 0 failed"
