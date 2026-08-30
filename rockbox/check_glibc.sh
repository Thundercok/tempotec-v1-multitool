#!/bin/bash
# Fail if an ELF needs a glibc symbol version newer than the V1's (2.22).
#
#   rockbox/check_glibc.sh work/rockbox/build-v1/rockbox.v1
#
# Uses readelf inside the colima VM (macOS has none); the VM mounts $HOME at
# the same path. Prints the offending symbols and exits 1 if there are any.
set -eu
MAX=${MAX_GLIBC:-2.22}
elf=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")

colima ssh -- bash -s "$elf" "$MAX" <<'EOF'
set -eu
elf=$1 max=$2
command -v readelf >/dev/null || { echo "no readelf in the VM (apt install binutils)" >&2; exit 2; }
# Read first, so a readelf failure stops here instead of looking like "ok".
info=$(readelf -V -W "$elf")
newer=$(printf '%s\n' "$info" | grep -o 'GLIBC_[0-9.]*' | sort -u | sed 's/GLIBC_//' |
        while read -r v; do
          [ "$(printf '%s\n%s\n' "$v" "$max" | sort -V | tail -1)" != "$max" ] && echo "$v"
        done || true)
if [ -z "$newer" ]; then
  echo "ok: needs nothing newer than GLIBC_$max"
  exit 0
fi
echo "needs glibc newer than $max:"
for v in $newer; do
  readelf --dyn-syms -W "$elf" | awk -v t="@GLIBC_$v" '$0 ~ t {print "  " $8}'
done
exit 1
EOF
