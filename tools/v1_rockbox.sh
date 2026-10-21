#!/bin/bash
# Try Rockbox on the V1 over ADB without flashing, and measure it against
# HiBy (the gate in docs/superpowers/plans/2026-12-02-rockbox-v1.md, Task 4).
#
#   tools/v1_rockbox.sh push [BUILD]   copy rockbox.v1 to the V1's flash over ADB
#   tools/v1_rockbox.sh card MOUNT [BUILD]
#                                      copy .rockbox/ and the theme to the card,
#                                      inserted in this Mac's reader at MOUNT
#                                      (LITE=1: without plugins)
#   tools/v1_rockbox.sh theme [BUILD]  stop Rockbox, copy the theme files that
#                                      changed to the card over ADB
#                                      (THEME=mono, the default: text only,
#                                      files from this repo; THEME=nightpod;
#                                      THEME=lite: the built-in look)
#   tools/v1_rockbox.sh stage DIR [BUILD]
#                                      only build the theme files in DIR/.rockbox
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
THEME=${THEME:-mono}
NIGHTPOD=${NIGHTPOD:-$root/work/themes/nightpod4/x/.rockbox}

sh_() { adb shell "$1" </dev/null | tr -d '\r'; }

need_build() {
  [ -f "$1/rockbox.v1" ] && [ -f "$1/rockbox.zip" ] && [ -d "$1/extra-fonts" ] ||
    { echo "no rockbox.v1/rockbox.zip/extra-fonts in $1 (rockbox/build.sh)" >&2; exit 1; }
}

# The theme and the fonts it names, in DIR/.rockbox. THEME=mono (the
# default) adds the Mono skins from rockbox/theme; THEME=nightpod adds
# Nightpod from $NIGHTPOD; THEME=lite keeps Rockbox's built-in look.
stage_theme() {
  mkdir -p "$2/.rockbox/fonts"
  cp "$root/rockbox/theme/v1-lite.cfg" "$2/.rockbox/config.cfg"
  cp "$1"/extra-fonts/*.fnt "$2/.rockbox/fonts/"
  case "$THEME" in
    mono) stage_mono "$2/.rockbox" ;;
    nightpod) stage_nightpod "$2/.rockbox" ;;
    lite) ;;
    *) echo "THEME must be mono, nightpod or lite, not $THEME" >&2; exit 1 ;;
  esac
}

# Mono: two skins and some colours, no bitmaps. Its other fonts
# (12-Adobe-Helvetica-Bold, 18-Adobe-Helvetica) come with rockbox.zip.
stage_mono() {
  mkdir -p "$1/wps"
  cp "$root/rockbox/theme/v1-mono.wps" "$root/rockbox/theme/v1-mono.sbs" "$1/wps/"
  cat "$root/rockbox/theme/v1-mono.cfg" >> "$1/config.cfg"
}

# Nightpod's skins and bitmaps, with every name shown in 18-Fixed instead
# of Inter (no CJK in Inter), so only one Inter font goes to the card.
stage_nightpod() {
  [ -f "$NIGHTPOD/wps/Nightpod.wps" ] ||
    { echo "no Nightpod in $NIGHTPOD (unzip nightpod4.zip there, or THEME=mono)" >&2; exit 1; }
  mkdir -p "$1/wps/Nightpod"
  cp "$NIGHTPOD"/wps/Nightpod/*.bmp "$1/wps/Nightpod/"
  cp "$NIGHTPOD"/fonts/15-Inter-Bold.fnt "$NIGHTPOD"/fonts/Inter-License.txt "$1/fonts/"
  # Now Playing: title (font 8) and artist/album (font 9).
  sed -e 's/^%Fl(8,20-Inter-SemiBold\.fnt)/%Fl(8,18-Fixed.fnt)/' \
      -e 's/^%Fl(9,20-Inter-V\.fnt)/%Fl(9,18-Fixed.fnt)/' \
      "$NIGHTPOD/wps/Nightpod.wps" > "$1/wps/Nightpod.wps"
  # Status bar: list title (font 3, one pixel taller to fit 18 px) and the
  # current track at the bottom (font 5, and the strip that clears below
  # it moves down a pixel). Font 9 is loaded but never used: drop it.
  sed -e 's/^%Fl(3,15-Inter-Bold\.fnt)/%Fl(3,18-Fixed.fnt)/' \
      -e 's/^%Fl(5,16-Inter-SemiBold\.fnt)/%Fl(5,18-Fixed.fnt)/' \
      -e '/^%Fl(9,16-Inter-V\.fnt)/d' \
      -e 's/^%V(56,5,-56,17,3)/%V(56,4,-56,18,3)/' \
      -e 's/^%dr(0,17,-,-,161317)/%dr(0,18,-,-,161317)/' \
      "$NIGHTPOD/wps/Nightpod.sbs" > "$1/wps/Nightpod.sbs"
  grep -q 'Inter-[SV]' "$1/wps/Nightpod.wps" "$1/wps/Nightpod.sbs" &&
    { echo "Nightpod skins still name a font left behind" >&2; exit 1; }
  cat "$root/rockbox/theme/v1-nightpod.cfg" >> "$1/config.cfg"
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
  # On a flashed V1 the launcher (hiby_player.sh) reboots when Rockbox
  # exits, which would land in the middle of the copy: stop it first. The
  # [r] keeps this command's own shell from matching.
  sh_ "for p in \$(pidof sh); do grep -q 'hiby_playe[r].sh' /proc/\$p/cmdline 2>/dev/null && kill -9 \$p; done; pidof rockbox >/dev/null && { kill -9 \$(pidof rockbox); sleep 1; }; rm -f $CARD/.rockbox/config.cfg.new"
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
  # SIGTERM lets Rockbox save its settings (only with patch 0004, 2026-12-07;
  # older builds showed a crash screen). The reboot brings HiBy back with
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
  stage) [ -n "${2:-}" ] || { echo "stage needs a directory" >&2; exit 1; }
         b=${3:-$root/work/rockbox/build-v1}; need_build "$b"; stage_theme "$b" "$2" ;;
  run) run ;;
  stop) stop ;;
  measure) [ -n "${2:-}" ] || { echo "measure needs a label" >&2; exit 1; }; measure "$2" "${3:-30}" ;;
  *) sed -n '5,19p' "$0" | sed 's/^# \{0,1\}//'; exit 1 ;;
esac
