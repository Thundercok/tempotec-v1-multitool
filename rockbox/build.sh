#!/bin/bash
# Build Rockbox for the V1 in the colima VM with the toolchain from
# rockbox/toolchain.sh. Output: work/rockbox/build-v1/rockbox.v1 (the
# program) and rockbox.zip (the .rockbox/ data folder for the card).
#
#   rockbox/build.sh            # configure if needed, then build
#   rockbox/build.sh clean      # start from an empty build directory
set -eu
here=$(cd "$(dirname "$0")" && pwd)
RB=$(cd "$here/../work/rockbox" && pwd)

colima status >/dev/null 2>&1 || colima start

colima ssh -- bash -s "$RB" "${1:-}" <<'EOF'
set -eu -o pipefail
RB=$1 mode=$2
export PATH=/opt/rockbox/bin:$PATH
command -v mipsel-rockbox-linux-gnu-gcc >/dev/null ||
  { echo "no toolchain in /opt/rockbox: run rockbox/toolchain.sh" >&2; exit 1; }
B=$RB/build-v1
[ "$mode" = clean ] && rm -rf "$B"
mkdir -p "$B" && cd "$B"
[ -f Makefile ] || ../tools/configure --target=tempotecv1 --type=n
make -j"$(nproc)"
make zip
file rockbox.v1
ls -l rockbox.v1 rockbox.zip
EOF
