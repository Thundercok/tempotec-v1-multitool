#!/bin/sh
# Puts a firmware package on a V1 that runs this project, over USB (adb). It is
# also the way back: give it TempoTec's own v1.upt.
#
#   sh firmware/flash.sh FILE.upt [--yes]
#
# Copies the package to the card, checks it there, points the start at the V1's
# recovery system and restarts. The recovery system does the writing. Settings and
# music are not touched. A V1 with the stock player has no adb: see INSTALL.md.
set -eu
[ $# -ge 1 ] && [ -f "$1" ] || { sed -n 2,10p "$0" | cut -c3- >&2; exit 2; }
file=$1 yes=${2:-}
CARD=/usr/data/mnt/sd_0
die() { echo "flash: $*" >&2; exit 1; }
v1() { adb shell "$@" | tr -d '\r'; }

command -v adb >/dev/null 2>&1 || die "adb is missing (macOS: brew install android-platform-tools)"
[ "$(adb devices | grep -c 'device$')" = 1 ] || die "connect exactly one V1 (adb devices lists it)"
case "$(v1 cat /proc/device-tree/compatible 2>/dev/null)$(v1 cat /proc/cpuinfo)" in
  *x1600*) ;; *) die "this does not look like a V1" ;; esac
v1 cat /proc/mtd | grep -q '"ota"' || die "this V1 has no partition named ota"
v1 "grep -q ' $CARD ' /proc/mounts && echo yes" | grep -q yes || die "the V1 has no card mounted"
pct=$(v1 cat /sys/class/power_supply/battery/capacity)
[ "${pct:-0}" -ge 40 ] || die "battery at ${pct:-?} %: charge it to 40 % first"
size=$(wc -c < "$file" | tr -d ' ')
[ "$size" -gt 10000000 ] || die "$file is too small to be a firmware package"
md5=$(python3 -I -c 'import hashlib,sys; print(hashlib.md5(open(sys.argv[1],"rb").read()).hexdigest())' "$file")
beside=$(dirname "$file")/v1_md5.txt
if [ -f "$beside" ]; then
  grep -q "$md5" "$beside" || die "$file does not match $beside: it was damaged or mixed up"
fi

echo "$file"
echo "md5 $md5, battery $pct %"
echo "This replaces the V1's system. Do not switch it off or pull the card for two minutes."
if [ "$yes" != --yes ]; then
  printf 'Type yes to go on: '
  read -r answer
  [ "$answer" = yes ] || die "nothing was done"
fi

adb push "$file" "$CARD/v1.upt.part" > /dev/null
there=$(v1 "sync; echo 3 > /proc/sys/vm/drop_caches; md5sum $CARD/v1.upt.part" | cut -d' ' -f1)
[ "$there" = "$md5" ] || { v1 "rm -f $CARD/v1.upt.part"; die "the copy on the card is damaged (md5 $there); nothing was flashed"; }
v1 "cd $CARD && rm -f v1_md5.txt && mv v1.upt.part v1.upt && echo '$md5  v1.upt' > v1_md5.txt && sync"
v1 "/usr/bin/bootmode.sh Recovery" > /dev/null
v1 'N=$(sed -n "s/^mtd\([0-9]*\): .* \"ota\"$/\1/p" /proc/mtd); nanddump -q -l 2048 /dev/mtd$N | head -c 11' |
  grep -q 'ota:kernel2' || die "could not point the start at the recovery system; nothing was flashed"
adb shell 'setsid sh -c "sleep 2; sync; reboot" </dev/null >/dev/null 2>&1 & sleep 1'
echo "The V1 restarts and writes the package now. This takes about a minute."
