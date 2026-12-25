#!/bin/sh
# Builds the V1 toolchain in an Ubuntu 24.04 container (native arch), on macOS
# via Colima/Docker. Sources go to $X/src, the toolchain to $X/v1.
#   sh tools/toolchain/docker_build.sh            (X defaults to ~/x-tools)
# The toolchain's binaries are Linux; run them only via docker_make.sh.
set -eu
X=${X:-$HOME/x-tools}
REPO=$(cd "$(dirname "$0")/../../.." && pwd)
mkdir -p "$X/src" "$X/v1"

docker run --rm \
    -v "$REPO":/repo:ro \
    -v "$X":/work \
    -v v1-build:/build -e BUILD=/build \
    ubuntu:24.04 sh -eu -c '
        export DEBIAN_FRONTEND=noninteractive
        apt-get update
        apt-get install -y --no-install-recommends \
            build-essential gawk bison flex texinfo m4 autoconf automake libtool \
            libgmp-dev libmpfr-dev libmpc-dev binutils-mipsel-linux-gnu git \
            ca-certificates wget file
        cd /repo/player
        sh tools/toolchain/fetch_sources.sh /work/src
        sh tools/toolchain/build_v1_toolchain.sh /work/src /work/v1
        /work/v1/bin/mipsel-linux-gnu-gcc --version | head -1
    '
echo "toolchain build finished"
