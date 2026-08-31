#!/bin/sh
# ELF report for a V1 player binary: class, machine, interpreter, needed
# libraries, the GLIBC and ALSA symbol versions it asks for, and its sha256.
# Exits 1 if it needs a glibc newer than MAX_GLIBC (default 2.22, the V1's),
# 3 if it is not a 32-bit little-endian MIPS file (ELF_ANY=1 skips that, for
# the host test).
#
#   sh tools/elf_report.sh build/player.v1      # in colima, needs binutils
#
# Passing is necessary, not sufficient: docs/build.md still asks for a
# sysroot built for glibc 2.22.
set -eu
[ $# -eq 1 ] || { echo "usage: $0 ELF" >&2; exit 2; }
elf=$1
max=${MAX_GLIBC:-2.22}
command -v readelf >/dev/null || { echo "no readelf (apt install binutils)" >&2; exit 2; }

[ -f "$elf" ] || { echo "no such file: $elf" >&2; exit 2; }

# Read everything first, so a readelf failure stops here instead of passing.
hdr=$(readelf -h -W "$elf") || exit 2
prog=$(readelf -l -W "$elf") || exit 2
dyn=$(readelf -d -W "$elf") || exit 2
ver=$(readelf -V -W "$elf") || exit 2

field() { printf '%s\n' "$hdr" | sed -n "s/^ *$1: *//p" | head -n 1; }
class=$(field Class)
data=$(field Data)
machine=$(field Machine)
flags=$(field Flags)
interp=$(printf '%s\n' "$prog" | sed -n 's/.*Requesting program interpreter: \(.*\)\]/\1/p')
needed=$(printf '%s\n' "$dyn" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | tr '\n' ' ' | sed 's/ $//')
glibc=$(printf '%s\n' "$ver" | grep -o 'GLIBC_[0-9][0-9.]*' | sed 's/GLIBC_//' | sort -u -V | tr '\n' ' ' | sed 's/ $//')
alsa=$(printf '%s\n' "$ver" | grep -o 'ALSA_[0-9][0-9.]*' | sort -u -V | tr '\n' ' ' | sed 's/ $//')
if command -v sha256sum >/dev/null; then
    sum=$(sha256sum "$elf" | cut -d' ' -f1)
else
    sum=$(shasum -a 256 "$elf" | cut -d' ' -f1)
fi

echo "file:        $elf"
echo "sha256:      $sum"
echo "class:       $class, $data"
echo "machine:     $machine"
echo "flags:       $flags"
echo "interpreter: ${interp:-none}"
echo "needed:      ${needed:-none}"
echo "glibc:       ${glibc:-none}"
echo "alsa:        ${alsa:-none}"

status=0
case "$class/$data/$machine" in
    ELF32/*little*/MIPS*) ;;
    *)
        if [ "${ELF_ANY:-}" != 1 ]; then
            echo "not a 32-bit little-endian MIPS file" >&2
            status=3
        fi
        ;;
esac

newer=""
for v in $glibc; do
    [ "$(printf '%s\n%s\n' "$v" "$max" | sort -V | tail -n 1)" = "$max" ] || newer="$newer $v"
done
if [ -n "$newer" ]; then
    echo "needs glibc newer than $max:"
    syms=$(readelf --dyn-syms -W "$elf")
    for v in $newer; do
        printf '%s\n' "$syms" | awk -v t="@GLIBC_$v" 'index($8, t) {print "  " $8}' | sort -u
    done
    exit 1
fi
[ "$status" -ne 0 ] || echo "ok: nothing newer than GLIBC_$max"
exit "$status"
