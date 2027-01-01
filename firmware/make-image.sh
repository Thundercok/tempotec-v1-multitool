#!/bin/sh
# Makes the firmware image for your V1 out of TempoTec's own 1.3 package, which
# you download yourself: this project does not hand out vendor files.
#
#   sh firmware/make-image.sh STOCK_1.3_v1.upt [OUT_FOLDER]      (default: image)
#
# Writes OUT_FOLDER/v1.upt and v1_md5.txt on this computer, and checks them.
# Nothing is sent to a V1. The next step is in INSTALL.md.
set -eu
[ $# = 1 ] || [ $# = 2 ] || { sed -n 2,9p "$0" | cut -c3- >&2; exit 2; }
here=$(cd "$(dirname "$0")" && pwd)
stock=$1 out=${2:-image}
STOCK_MD5=91fd8a5f4772c2c4a0e4456a77bda8bc      # V1 firmware 1.3, the only one tried

die() { echo "make-image: $*" >&2; exit 1; }

for t in python3 unsquashfs mksquashfs xorriso bsdtar; do
  command -v "$t" >/dev/null 2>&1 || die "$t is missing.
  macOS:          brew install squashfs xorriso
  Debian/Ubuntu:  sudo apt install python3 squashfs-tools xorriso libarchive-tools"
done
[ -f "$stock" ] || die "no such file: $stock"
got=$(python3 -I -c 'import hashlib,sys; print(hashlib.md5(open(sys.argv[1],"rb").read()).hexdigest())' "$stock")
[ "$got" = "$STOCK_MD5" ] || die "this is not the V1's firmware 1.3 (v1.upt, 39,925,760 bytes).
  its md5:   $got
  expected:  $STOCK_MD5
  An image made from another version was never tried, so none is made."

# In a release the programs stand beside the folder firmware/; in a clone they are built.
root=$here/..
for d in "$root" "$root/player/build"; do
  if [ -f "$d/player.v1" ] && [ -f "$d/v1-boot.v1" ] && [ -f "$d/v1-find.v1" ]; then bin=$d; break; fi
done
[ -n "${bin:-}" ] || die "player.v1, v1-boot.v1 and v1-find.v1 are missing: use a release, or build them (docs/build.md)"

[ ! -e "$out/v1.upt" ] || die "$out/v1.upt exists already; move it away first"
mkdir -p "$out"
sh "$here/os/build.sh" "$stock" "$bin/player.v1" "$bin/v1-boot.v1" "$out/v1.upt" "$bin/v1-find.v1"
if ! python3 -I "$here/os/check.py" "$stock" "$bin/player.v1" "$bin/v1-boot.v1" "$out/v1.upt"; then
  mv "$out/v1.upt" "$out/BAD-do-not-flash.upt"
  rm -f "$out/v1_md5.txt"
  die "the check found something wrong; do not flash this image"
fi
echo
echo "Ready: $out/v1.upt and $out/v1_md5.txt. Go on with INSTALL.md, step 3."
