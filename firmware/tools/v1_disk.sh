#!/bin/bash
# Copy files to the V1's microSD over the USB cable while ADB stays up (macOS).
# Installs firmware/tools/device/v1-usbdisk on the V1 (/usr/data/bin, survives firmware
# updates) and drives it.
#
#   firmware/tools/v1_disk.sh on [--ro]  export the card; it mounts on the Mac
#   firmware/tools/v1_disk.sh off      eject on the Mac, give the card back, reboot the V1
#   firmware/tools/v1_disk.sh status
#
# Needs the enable-adb firmware. Set ANDROID_SERIAL if more than one adb device.
set -u
here=$(cd "$(dirname "$0")" && pwd)
SRC=$here/device/v1-usbdisk
DST=/usr/data/bin/v1-usbdisk
MEDIA="File-Stor Gadget"   # Linux f_mass_storage's default product name

sh_() { adb shell "$1" </dev/null | tr -d '\r'; }

wait_adb() {
  for _ in $(seq 1 90); do
    adb get-state </dev/null 2>/dev/null | grep -q device && return 0
    sleep 1
  done
  echo "adb did not come back" >&2; return 1
}

# The whole-disk node of the exported card, e.g. /dev/disk4, or nothing.
v1_disk() {
  for d in $(diskutil list external physical | awk '/^\/dev\//{print $1}'); do
    diskutil info "$d" | grep -q "Media Name: *$MEDIA" && { echo "$d"; return; }
  done
}

install() {
  want=$(md5 -q "$SRC")
  have=$(sh_ "md5sum $DST 2>/dev/null" | awk '{print $1}')
  [ "$want" = "$have" ] && return
  sh_ "mkdir -p ${DST%/*}" >/dev/null
  adb push "$SRC" "$DST" </dev/null >/dev/null && sh_ "chmod 755 $DST" >/dev/null
  echo "installed $DST"
}

case "${1:-}" in
  on)
    wait_adb && install
    ro_flag=""
    [ "${2:-}" = "--ro" ] && ro_flag=" --ro"
    [ "${2:-}" = "--rw" ] && ro_flag=" --rw"
    sh_ "$DST on$ro_flag"
    for _ in $(seq 1 20); do d=$(v1_disk); [ -n "$d" ] && break; sleep 1; done
    wait_adb; sh_ "cat /tmp/v1-usbdisk.log"
    [ -n "${d:-}" ] || { echo "no disk appeared"; exit 1; }
    for _ in $(seq 1 10); do
      mp=$(diskutil info "${d}s1" 2>/dev/null | sed -n 's/^ *Mount Point: *//p')
      [ -n "$mp" ] && break; sleep 1
    done
    echo "card at ${mp:-$d (not mounted yet)}"
    ;;
  off)
    d=$(v1_disk)
    if [ -n "$d" ]; then
      # Spotlight can hold the volume for a moment; retry.
      for _ in 1 2 3 4 5; do diskutil eject "$d" && break; sleep 3; done
      [ -z "$(v1_disk)" ] || { echo "could not eject $d, not giving the card back"; exit 1; }
    fi
    wait_adb && sh_ "$DST off"
    # `off` reboots the V1 when `on` stopped the player (see v1-usbdisk), and
    # the reboot clears /tmp, so report with `status` once ADB is back.
    echo "waiting for the V1 (it reboots if the player was stopped)..."
    sleep 8; wait_adb && sleep 5 && sh_ "$DST status"
    ;;
  status)
    wait_adb && install && sh_ "$DST status"
    d=$(v1_disk)
    if [ -n "$d" ]; then echo "on the Mac: $d"; fi
    ;;
  *)
    sed -n '2,10p' "$0"; exit 1 ;;
esac
