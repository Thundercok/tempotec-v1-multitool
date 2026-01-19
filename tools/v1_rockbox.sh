#!/bin/bash
# Try Rockbox on the V1 over ADB without flashing, and measure it against
# HiBy (the gate in docs/superpowers/plans/2026-12-02-rockbox-v1.md, Task 4).
#
#   tools/v1_rockbox.sh push [BUILD]   copy rockbox.v1, .rockbox/ and the theme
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

push() {
  build=${1:-$root/work/rockbox/build-v1}
  [ -f "$build/rockbox.v1" ] && [ -f "$build/rockbox.zip" ] ||
    { echo "no rockbox.v1/rockbox.zip in $build (rockbox/build.sh)" >&2; exit 1; }
  stage=$(mktemp -d)
  trap 'rm -rf "$stage"' EXIT
  unzip -q "$build/rockbox.zip" -d "$stage"
  cp "$root/rockbox/theme/v1-lite.cfg" "$stage/.rockbox/config.cfg"
  sh_ "mkdir -p ${BIN%/*}"
  adb push "$build/rockbox.v1" "$BIN" </dev/null
  sh_ "chmod 755 $BIN"
  adb push "$stage/.rockbox" "$CARD/" </dev/null
  sh_ "sync; ls -la $BIN; du -sh $CARD/.rockbox"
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
  run) run ;;
  stop) stop ;;
  measure) [ -n "${2:-}" ] || { echo "measure needs a label" >&2; exit 1; }; measure "$2" "${3:-30}" ;;
  *) sed -n '5,10p' "$0" | sed 's/^# \{0,1\}//'; exit 1 ;;
esac
