#!/bin/sh
# Checks tools/elf_report.sh on a host binary: the limit is honoured both
# ways, and a host (non-MIPS) file is refused unless ELF_ANY=1.
set -eu
cd "$(dirname "$0")/.."
make -s tests/test_tags
bin=tests/test_tags
status=0
expect() {
    want=$1; what=$2; shift 2
    set +e
    "$@" >/dev/null 2>&1
    got=$?
    set -e
    if [ "$got" -eq "$want" ]; then echo "PASS $what"; else echo "FAIL $what (exit $got, want $want)"; status=1; fi
}
expect 0 "a high glibc limit passes" env ELF_ANY=1 MAX_GLIBC=99.0 sh tools/elf_report.sh "$bin"
expect 1 "a glibc newer than the limit fails" env ELF_ANY=1 MAX_GLIBC=2.0 sh tools/elf_report.sh "$bin"
expect 3 "a host file is not a V1 binary" env MAX_GLIBC=99.0 sh tools/elf_report.sh "$bin"
expect 2 "a missing file stops" sh tools/elf_report.sh tests/no-such-file
exit $status
