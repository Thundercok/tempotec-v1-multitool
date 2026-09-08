#!/bin/sh
# ASan + UBSan in a Linux container (sanitizer builds hang on this Mac).
# Uses an image that is already here and has gcc; nothing is downloaded.
#   sh lm/tests/san.sh          (needs work/lm/ from export.py and compare.py)
set -eu
REPO=$(cd "$(dirname "$0")/../.." && pwd)
IMAGE=${IMAGE:-plebench-builder:5f1332de50594db5}
docker run --rm --platform ${PLATFORM:-linux/amd64} --network none --entrypoint sh -v "$REPO/lm":/lm:ro -v "$REPO/work/lm":/w:ro \
    --tmpfs /t:exec "$IMAGE" -euc '
    gcc --version | head -1
    S="-std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all -fno-omit-frame-pointer"
    gcc $S -o /t/bad /lm/tests/test_bad.c /lm/lm.c -lm
    gcc $S -o /t/lm /lm/lm_main.c /lm/lm.c -lm
    # Both sanitizers must catch a planted bug, or a clean run means nothing.
    printf "%s\n" "#include <stdlib.h>" "int main(int c, char **v) { (void)v; volatile char *p = malloc(c); p[c] = 1; return 0; }" > /t/a.c
    printf "%s\n" "int main(int c, char **v) { (void)v; int x = 0x7FFFFFFF; x += c; return x == 5; }" > /t/u.c
    for k in a u; do
        gcc $S -o /t/$k /t/$k.c
        if /t/$k 2>/t/$k.log; then echo "sanitizer $k missed a planted bug"; exit 1; fi
        grep -m1 -oE "heap-buffer-overflow|signed integer overflow" /t/$k.log
    done
    pids=
    for q in q8 f32; do /t/bad /w/tiny.$q.lm /t/x.$q > /t/bad.$q 2>&1 & pids="$pids $!"; done
    for q in tiny.q8 tiny.f32 small.q8; do
        /t/lm --mmap --selftest /w/${q%.*}.gold /w/$q.lm > /t/self.$q 2>&1 & pids="$pids $!"
    done
    rc=0
    for p in $pids; do wait $p || rc=1; done
    tail -n 30 /t/bad.* /t/self.*
    [ $rc = 0 ]
    /t/lm /w/tiny.q8.lm "regex for iso date"
    echo "sanitizers: clean"'
