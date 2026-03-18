#!/bin/bash
# Build Rockbox's MIPS Linux toolchain (mipsel-rockbox-linux-gnu: gcc 9.5.0,
# glibc 2.27, alsa-lib 1.0.26) inside the colima Linux VM. Safe to re-run.
#
#   rockbox/toolchain.sh
#
# glibc does not build on macOS's case-insensitive disk, so the build runs on
# the VM's own disk (~/rbdev in the VM) and installs to /opt/rockbox there.
# Needs work/rockbox (the Rockbox source, see rockbox/README.md).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
RB=$here/../../work/rockbox
[ -f "$RB/tools/rockboxdev.sh" ] || { echo "no Rockbox source in $RB" >&2; exit 1; }
RB=$(cd "$RB" && pwd)

colima status >/dev/null 2>&1 || colima start

# The VM mounts $HOME at the same path, so $RB is valid inside it.
colima ssh -- bash -s "$RB" <<'EOF'
set -eu -o pipefail
RB=$1
if [ -x /opt/rockbox/bin/mipsel-rockbox-linux-gnu-gcc ]; then
  /opt/rockbox/bin/mipsel-rockbox-linux-gnu-gcc --version | head -1
  exit 0
fi
sudo apt-get update -q
sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -q \
  build-essential bison flex texinfo gawk python3 wget curl file \
  autoconf automake libtool libtool-bin gettext perl zip unzip bc rsync \
  xz-utils bzip2 patch libgmp-dev libmpfr-dev libmpc-dev
# rockboxdev.sh's reqtools: gcc g++ xz bzip2 gzip make patch makeinfo automake
# libtool autoconf flex bison; checklib: gmp mpfr mpc (Ubuntu: libtool-bin has
# the libtool command, lib*-dev the libraries).
sudo mkdir -p /opt/rockbox && sudo chown "$(id -u):$(id -g)" /opt/rockbox
mkdir -p ~/rbdev/build ~/rbdev/dl
cd ~/rbdev
"$RB/tools/rockboxdev.sh" --target=y --prefix=/opt/rockbox \
  --builddir="$HOME/rbdev/build" --dlwhere="$HOME/rbdev/dl" 2>&1 | tee ~/rbdev/build.log
/opt/rockbox/bin/mipsel-rockbox-linux-gnu-gcc --version | head -1
EOF
