#!/bin/sh
# Builds our own OS image for the V1 (docs/own-os.md). It only writes OUT and
# OUT_md5.txt on this computer: nothing is copied to the V1 and nothing is
# flashed.
#
#   sh firmware/os/build.sh STOCK.upt PLAYER BOOT OUT.upt [FIND]
#
# STOCK.upt  the vendor's 1.3 package (kernel and libraries come from it)
# PLAYER     player.v1, the spare copy that goes into the image
# BOOT       v1-boot.c built for the V1 (make boot in player/)
# FIND       optional v1-find.v1; looked for beside PLAYER when omitted
set -eu
[ $# = 4 ] || [ $# = 5 ] || { sed -n 2,13p "$0" >&2; exit 2; }
here=$(cd "$(dirname "$0")" && pwd)
stock=$1 player=$2 boot=$3 out=$4
findbin=${5:-$(dirname "$player")/v1-find.v1}
[ -f "$findbin" ] || { echo "v1-find.v1 is missing: build firmware/sync/v1-find.c for the V1" >&2; exit 1; }
[ ! -e "$out" ] || { echo "$out exists; not overwriting it" >&2; exit 1; }
mkdir -p "$(dirname "$out")"

# bt-dac.sh: beside the launcher in a release, under player/tools in a clone.
btdac=$here/../tools/device/bt-dac.sh
[ -f "$btdac" ] || btdac=$here/../../player/tools/bt-dac.sh
hid=$here/../tools/device/v1-hid
[ -f "$hid" ] || hid=$here/../../player/tools/device/v1-hid
set -- --add "$player:/usr/bin/v1-player:755" \
  --add "$here/../tools/device/v1-player-launcher:/usr/bin/hiby_player.sh:755" \
  --add "$here/../tools/device/v1-usbdisk:/usr/bin/v1-usbdisk:755" \
  --add "$here/../tools/device/v1-usbdac:/usr/bin/v1-usbdac:755" \
  --add "$hid:/usr/bin/v1-hid:755" \
  --add "$btdac:/usr/bin/v1-bt-dac:755" \
  --add "$boot:/usr/bin/v1-boot:755" \
  --add "$findbin:/usr/bin/v1-find:755" \
  --add "$here/../sync/v1-sync:/usr/bin/v1-sync:755" \
  --add "$here/rootfs/etc/v1-boot.raw:/etc/v1-boot.raw:644" \
  --add "$here/rootfs/etc/logo.jpeg:/etc/logo.jpeg:644"
for f in etc/init.d/rcS etc/init.d/rcK usr/bin/v1-adb usr/bin/v1-data usr/bin/v1-radio \
         usr/bin/v1-ui usr/bin/v1-guard usr/libexec/v1os/wpa_supplicant usr/libexec/v1os/bluetoothctl; do
  set -- "$@" --add "$here/rootfs/$f:/$f:755"
done
while read -r path _; do
  case "$path" in ''|'#'*) continue ;; esac
  set -- "$@" --remove "$path"
done < "$here/remove.txt"

exec python3 -I "$here/../tools/upt_pack.py" "$stock" "$out" "$@"
