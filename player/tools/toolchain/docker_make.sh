#!/bin/sh
# Runs make in player/ inside a container with the V1 toolchain ($X/v1, built
# by docker_build.sh; its binaries are Linux and expect /work/v1).
#   sh player/tools/toolchain/docker_make.sh device elf-report
set -eu
X=${X:-$HOME/x-tools}
REPO=$(cd "$(dirname "$0")/../../.." && pwd)
docker image inspect v1-toolchain >/dev/null 2>&1 || printf '%s\n' \
    'FROM ubuntu:24.04' \
    'RUN apt-get update && apt-get install -y --no-install-recommends make libmpc3 libmpfr6 libgmp10 zlib1g && rm -rf /var/lib/apt/lists/*' \
    | docker build -t v1-toolchain -
docker run --rm -v "$REPO":/repo -v "$X":/work -w /repo/player \
    -e PATH=/work/v1/bin:/usr/sbin:/usr/bin:/sbin:/bin v1-toolchain \
    make CC=mipsel-linux-gnu-gcc OUT=build/player.v1 "$@"
