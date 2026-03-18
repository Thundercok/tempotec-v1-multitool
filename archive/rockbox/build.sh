#!/bin/bash
# Build Rockbox for the V1 in the colima VM with the toolchain from
# rockbox/toolchain.sh. Output: work/rockbox/build-v1/rockbox.v1 (the
# program), rockbox.zip (the .rockbox/ data folder for the card) and
# extra-fonts/ (fonts the V1 theme needs that the zip does not include).
#
#   rockbox/build.sh            # configure if needed, then build
#   rockbox/build.sh clean      # start from an empty build directory
set -eu
here=$(cd "$(dirname "$0")" && pwd)
RB=$(cd "$here/../../work/rockbox" && pwd)

colima status >/dev/null 2>&1 || colima start

colima ssh -- bash -s "$RB" "${1:-}" <<'EOF'
set -eu -o pipefail
RB=$1 mode=$2
export PATH=/opt/rockbox/bin:$PATH
command -v mipsel-rockbox-linux-gnu-gcc >/dev/null ||
  { echo "no toolchain in /opt/rockbox: run rockbox/toolchain.sh" >&2; exit 1; }
# Build through a short path: with the long macOS home path, the command that
# writes make.dep exceeds Linux's argument size limit ("Argument list too long").
sudo ln -sfn "$RB" /rb
B=/rb/build-v1
[ "$mode" = clean ] && rm -rf "$B"
mkdir -p "$B" && cd "$B"
grep -qs '^export ROOTDIR=/rb$' Makefile || ../tools/configure --target=tempotecv1 --type=n
make -j"$(nproc)"
make zip
# Fonts the theme uses that make zip leaves out (rockbox/theme/v1-lite.cfg).
mkdir -p extra-fonts
[ extra-fonts/convbdf -nt ../tools/convbdf.c ] || gcc -O2 -o extra-fonts/convbdf ../tools/convbdf.c
extra-fonts/convbdf -f -o extra-fonts/18-Fixed.fnt ../fonts/18-Fixed.bdf
# Mono's big elapsed time (digits only, so no CJK needed).
extra-fonts/convbdf -f -o extra-fonts/35-Adobe-Helvetica-Bold.fnt ../fonts/35-Adobe-Helvetica-Bold.bdf
file rockbox.v1
ls -l rockbox.v1 rockbox.zip
EOF
