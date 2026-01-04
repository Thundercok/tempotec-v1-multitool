#!/bin/sh
# Check out the sources build_v1_toolchain.sh needs into SRC, one shallow
# clone per release tag (about 2 GB on disk with the .git folders).
#
#   sh tools/toolchain/fetch_sources.sh SRC
#
# GitHub mirrors, because they were the reachable ones when this was written:
# gcc-mirror/gcc and bminor/glibc mirror the GNU repositories, gregkh/linux is
# the stable kernel tree, alsa-project/alsa-lib is upstream. The release
# tarballs from ftp.gnu.org, kernel.org and alsa-project.org work as well:
# unpack them into SRC under the same directory names.
set -eu
[ $# -eq 1 ] || { echo "usage: $0 SRC" >&2; exit 2; }
mkdir -p "$1"
cd "$1"
get() { # dir repo tag
    if [ -d "$1" ]; then
        echo "$1: present, $(git -C "$1" describe --tags 2>/dev/null || echo 'not a git checkout')"
        return
    fi
    git clone -q --depth 1 --branch "$3" "https://github.com/$2" "$1"
    echo "$1: $(git -C "$1" rev-parse HEAD) ($3)"
}
get gcc-9.5.0       gcc-mirror/gcc          releases/gcc-9.5.0
get glibc-2.22      bminor/glibc            glibc-2.22
get linux-4.4.94    gregkh/linux            v4.4.94
get alsa-lib-1.0.26 alsa-project/alsa-lib   v1.0.26
if [ ! -d binutils-2.26 ]; then
    # Release tarball from sourceware.org (no GitHub mirror used here).
    wget -qO- https://sourceware.org/pub/binutils/releases/binutils-2.26.tar.gz | tar xz
    echo "binutils-2.26: unpacked release tarball"
else
    echo "binutils-2.26: present"
fi
