#!/bin/bash
# Try Rockbox on the V1 over ADB without flashing, and measure it against
# HiBy (the gate in docs/superpowers/plans/2026-12-02-rockbox-v1.md, Task 4).
#
#   tools/v1_rockbox.sh push [BUILD]   copy rockbox.v1 to the V1's flash over ADB
#   tools/v1_rockbox.sh card MOUNT [BUILD]
#                                      copy .rockbox/ and the theme to the card,
#                                      inserted in this Mac's reader at MOUNT
#                                      (LITE=1: without plugins)
#   tools/v1_rockbox.sh theme [BUILD]  stop Rockbox, copy only the theme config
#                                      and its fonts to the card over ADB
#   tools/v1_rockbox.sh run            stop HiBy, start Rockbox in the background
#   tools/v1_rockbox.sh stop           stop Rockbox and reboot (HiBy comes back)
#   tools/v1_rockbox.sh measure LABEL [SECONDS]
#                                      RAM and CPU of whichever player runs,
#                                      appended to work/logs/<date>_rockbox_vs_hiby.txt
#
# BUILD defaults to work/rockbox/build-v1. Needs the enable-adb firmware.
#
# Audio caveat: the audio driver needs an 8 MiB contiguous DMA buffer, which
# is only reliably free right after boot (docs/hardware.md). Rockbox started
# here, after HiBy, may play static; that says nothing about the flashed
# build, where Rockbox is the first to open the device.
set -eu -o pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$here/..
CARD=/usr/data/mnt/sd_0
BIN=/usr/data/bin/rockbox
LOG=$root/work/logs/$(date +%Y%m%d)_rockbox_vs_hiby.txt

sh_() { adb shell "$1" </dev/null | tr -d '\r'; }

need_build() {
  [ -f "$1/rockbox.v1" ] && [ -f "$1/rockbox.zip" ] && [ -d "$1/extra-fonts" ] ||
    { echo "no rockbox.v1/rockbox.zip/extra-fonts in $1 (rockbox/build.sh)" >&2; exit 1; }
}

# The theme and the fonts it names, in DIR/.rockbox.
stage_theme() {
  mkdir -p "$2/.rockbox/fonts"
  cp "$root/rockbox/theme/v1-lite.cfg" "$2/.rockbox/config.cfg"
  cp "$1"/extra-fonts/*.fnt "$2/.rockbox/fonts/"
}

# Stop Rockbox and copy only the theme files that changed.
theme() {
  build=${1:-$root/work/rockbox/build-v1}
  need_build "$build"
  stage=$(mktemp -d)
  trap 'rm -rf "$stage"' EXIT
  stage_theme "$build" "$stage"
  # kill -9 so Rockbox cannot save over the new config on the way out. Then
  # drop config.cfg.new: a Rockbox that saved before it died leaves one, and
  # the next start renames it over config.cfg (apps/settings.c settings_load).
  sh_ "pidof rockbox >/dev/null && { kill -9 \$(pidof rockbox); sleep 1; }; rm -f $CARD/.rockbox/config.cfg.new"
  want=$(cd "$stage/.rockbox" && find . -type f -exec md5 -r {} + | sort -k2)
  have() {
    echo "$want" | while read -r _ f; do
      sh_ "md5sum $CARD/.rockbox/${f#./} 2>/dev/null" | awk -v f="$f" '{print $1, f}'
    done
  }
  # The card is failing (docs/hardware.md): write only files that changed.
  { diff <(echo "$want") <(have) || true; } | sed -n 's/^< [^ ]* //p' | while read -r f; do
    echo "push $f"
    adb push "$stage/.rockbox/$f" "$CARD/.rockbox/${f#./}" </dev/null >/dev/null
  done
  sh_ "sync"
  [ "$want" = "$(have)" ] && echo "theme copied and verified" ||
    { echo "mismatch after copy:"; diff <(echo "$want") <(have); exit 1; }
}

# Only the program goes over ADB: it lives in internal flash, not on the card.
push() {
  build=${1:-$root/work/rockbox/build-v1}
  need_build "$build"
  sh_ "mkdir -p ${BIN%/*}"
  adb push "$build/rockbox.v1" "$BIN" </dev/null
  sh_ "chmod 755 $BIN; sync; ls -la $BIN"
}

# .rockbox/ is thousands of small files. Writing them through the V1 reset
# the card and corrupted /.rockbox on 2026-12-02 (docs/hardware.md), so copy
# them with the card in this Mac's reader, then compare every file.
card() {
  mnt=${1%/} build=${2:-$root/work/rockbox/build-v1}
  need_build "$build"
  mount | grep -q " on $mnt (msdos" ||
    { echo "$mnt is not a mounted FAT card" >&2; exit 1; }
  [ -e "$mnt/.rockbox" ] &&
    { echo "$mnt/.rockbox exists; remove it yourself first" >&2; exit 1; }
  stage=$(mktemp -d)
  trap 'rm -rf "$stage"' EXIT
  unzip -q "$build/rockbox.zip" -d "$stage"
  stage_theme "$build" "$stage"
  # LITE=1: leave out the plugins (25 MB of the 33 MB), the debug symbols and
  # the second copy of the program (it runs from flash). Enough to play and
  # measure, with less written to a doubtful card.
  [ "${LITE:-}" = 1 ] && rm -rf "$stage/.rockbox/rocks" "$stage/.rockbox/debug" "$stage/.rockbox/rockbox.v1"
  cp -RX "$stage/.rockbox" "$mnt/"
  # macOS still writes a ._ AppleDouble file per file on FAT for the
  # com.apple.provenance attribute, which -X does not drop. Rockbox ignores
  # them; delete them so the card holds only what the zip had.
  find "$mnt/.rockbox" -name '._*' -delete
  sync
  # Compare after the cache is gone, so the check reads the card, not RAM.
  dev=$(diskutil info "$mnt" | awk -F': *' '/Device Node/ {print $2}')
  diskutil unmount "$mnt" >/dev/null && diskutil mount "$dev" >/dev/null
  mnt=$(diskutil info "$dev" | awk -F': *' '/Mount Point/ {print $2}')
  diff -r "$stage/.rockbox" "$mnt/.rockbox" &&
    echo "copied and verified: $(find "$mnt/.rockbox" -type f | wc -l | tr -d ' ') files in $mnt"
}

# Same order as tools/device/v1-usbdisk: hiby_player.sh reboots the V1 when
# the player exits, so stop the wrapper first, then the player.
run() {
  sh_ '
    pid=$(pidof hiby_player) && {
      ppid=$(awk "/^PPid/{print \$2}" /proc/$pid/status)
      case "$(tr "\0" " " < /proc/$ppid/cmdline)" in
        *hiby_player.sh*) kill $ppid ;;
        *) echo "player parent is not hiby_player.sh, stopping nothing"; exit 1 ;;
      esac
      sleep 1
      [ -d /proc/$ppid ] && { echo "hiby_player.sh still running"; exit 1; }
      killall hiby_player
      for i in 1 2 3 4 5; do sleep 1; pidof hiby_player >/dev/null || break; done
      pidof hiby_player >/dev/null && killall -9 hiby_player && sleep 1
    }
    pidof rockbox >/dev/null && { echo "rockbox already running"; exit 0; }
    cd / && setsid '"$BIN"' </dev/null >/tmp/rockbox.log 2>&1 &
    sleep 3
    pidof rockbox >/dev/null && echo "rockbox running, log /tmp/rockbox.log" ||
      { echo "rockbox exited:"; cat /tmp/rockbox.log; exit 1; }'
}

stop() {
  # SIGTERM lets Rockbox save its settings; the reboot brings HiBy back with
  # its audio buffer.
  sh_ 'killall rockbox 2>/dev/null; sleep 2; tail -20 /tmp/rockbox.log; sync; reboot'
}

measure() {
  label=$1 secs=${2:-30}
  pid=$(sh_ 'pidof rockbox || pidof hiby_player' | awk '{print $1}')
  [ -n "$pid" ] || { echo "neither rockbox nor hiby_player is running" >&2; exit 1; }
  mkdir -p "${LOG%/*}"
  {
    echo "== $label  $(date '+%Y-%m-%d %H:%M:%S')  pid $pid  $secs s"
    sh_ "grep -E '^(Name|VmRSS|VmHWM|Threads)' /proc/$pid/status; grep MemAvailable /proc/meminfo"
    echo "buddyinfo: $(sh_ "cat /proc/buddyinfo")"
    # busybox top: find the %CPU column from the header, average it for $pid.
    sh_ "top -b -d 1 -n $secs" | awk -v pid="$pid" '
      /%CPU/ { for (i = 1; i <= NF; i++) if ($i == "%CPU") col = i }
      col && $1 == pid { v = $col; sub("%", "", v); sum += v; n++; if (v > max) max = v }
      END { if (n) printf "CPU %%: mean %.1f, max %.1f over %d samples\n", sum / n, max, n
            else print "CPU %: no samples" }'
  } | tee -a "$LOG"
}

case "${1:-}" in
  push) push "${2:-}" ;;
  card) [ -n "${2:-}" ] || { echo "card needs the card's mount point" >&2; exit 1; }; card "$2" "${3:-}" ;;
  theme) theme "${2:-}" ;;
  run) run ;;
  stop) stop ;;
  measure) [ -n "${2:-}" ] || { echo "measure needs a label" >&2; exit 1; }; measure "$2" "${3:-30}" ;;
  *) sed -n '5,16p' "$0" | sed 's/^# \{0,1\}//'; exit 1 ;;
esac
