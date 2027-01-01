#!/bin/sh
# Packs a release: the two programs for the V1 and what puts them into an image.
#
#   sh firmware/release.sh VERSION PLAYER BOOT OUT_FOLDER [FIND]
#
# PLAYER is player.v1 (make device), BOOT is v1-boot.v1 (make boot). FIND is
# v1-find.v1 beside PLAYER when omitted. No vendor file goes in. The same
# input gives the same zip.
set -eu
[ $# = 4 ] || [ $# = 5 ] || { sed -n 2,8p "$0" | cut -c3- >&2; exit 2; }
root=$(cd "$(dirname "$0")/.." && pwd)
name=v1-multitool-$1 player=$2 boot=$3
findbin=${5:-$(dirname "$player")/v1-find.v1}
[ -f "$findbin" ] || { echo "v1-find.v1 is missing" >&2; exit 1; }
mkdir -p "$4"
out=$(cd "$4" && pwd)
[ ! -e "$out/$name.zip" ] || { echo "$out/$name.zip exists already" >&2; exit 1; }
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
d=$tmp/$name
mkdir -p "$d/firmware/tools/device" "$d/licences"
cp "$root/INSTALL.md" "$root/LICENSE" "$d/"
cp "$player" "$d/player.v1"
cp "$boot" "$d/v1-boot.v1"
cp "$findbin" "$d/v1-find.v1"
mkdir -p "$d/firmware/sync"
cp "$root/firmware/sync/v1-sync" "$root/firmware/sync/v1-find.c" "$d/firmware/sync/"
cp "$root/firmware/make-image.sh" "$root/firmware/flash.sh" "$d/firmware/"
cp -R "$root/firmware/os" "$d/firmware/os"
cp "$root/firmware/tools/upt_pack.py" "$root/firmware/tools/upt_unpack.py" "$root/firmware/tools/dump_mtd.sh" "$d/firmware/tools/"
cp "$root/firmware/tools/device/v1-player-launcher" "$root/firmware/tools/device/v1-usbdisk" \
  "$root/firmware/tools/device/v1-usbdac" \
   "$root/player/tools/bt-dac.sh" "$root/player/tools/device/v1-hid" "$d/firmware/tools/device/"
cp "$root/player/third_party/README.md" "$d/licences/third-party.md"
cp "$root/player/third_party/Galmuri-OFL.md" "$d/licences/"
find "$d" \( -name __pycache__ -o -name .DS_Store \) -prune -exec rm -rf {} +
(cd "$d" && find . -type f ! -name SHA256SUMS | LC_ALL=C sort | xargs shasum -a 256 > SHA256SUMS)
find "$d" -exec touch -t 202612260000 {} +
(cd "$tmp" && find "$name" | LC_ALL=C sort | zip -q -X -@ "$out/$name.zip")
(cd "$out" && shasum -a 256 "$name.zip")
