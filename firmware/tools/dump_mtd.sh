#!/bin/bash
# Back up every MTD partition of the V1 over ADB (read-only: nanddump).
#
# The V1's adbd (Ingenic, old) has no `exec-out`, and the device has ~23 MB of
# free RAM, so each partition is read in 4 MiB pieces: nanddump into /tmp on the
# device, `adb pull`, compare the device-side and host-side MD5, delete, repeat.
# Bad blocks are padded with 0xFF (--bb=padbad) so offsets stay correct.
#
# Output: <outdir>/mtdN_<name>.bin, proc_mtd.txt, SHA256SUMS.
# Usage: ANDROID_SERIAL=<serial> firmware/tools/dump_mtd.sh [outdir]   (default work/dump/<date>)
set -u
out=${1:-work/dump/$(date +%Y%m%d)}
PIECE=$((4 * 1024 * 1024))
TMP=/tmp/mtd_piece.bin

# </dev/null: adb shell otherwise eats the caller's stdin (the partition list).
sh_() { adb shell "$1" </dev/null | tr -d '\r'; }

mkdir -p "$out"
sh_ 'cat /proc/mtd' > "$out/proc_mtd.txt"
parts=$(sed -n 's/^mtd\([0-9]*\): \([0-9a-f]*\) [0-9a-f]* "\(.*\)"$/\1 \2 \3/p' "$out/proc_mtd.txt")
[ -n "$parts" ] || { echo "no MTD table (device not reachable?)" >&2; exit 1; }

while read -r n hexsize name; do
  size=$((16#$hexsize))
  f="$out/mtd${n}_${name}.bin"
  [ -f "$f" ] && [ "$(stat -f %z "$f")" = "$size" ] && { echo "mtd$n $name: already done"; continue; }
  : > "$f.part"
  for ((off = 0; off < size; off += PIECE)); do
    len=$(( size - off < PIECE ? size - off : PIECE ))
    ok=""
    for try in 1 2 3 4 5; do
      want=$(sh_ "rm -f $TMP; nanddump -q --bb=padbad -s $off -l $len -f $TMP /dev/mtd$n && md5sum $TMP" | awk '{print $1}')
      adb pull "$TMP" "$out/.piece" </dev/null >/dev/null 2>&1
      got=$(md5 -q "$out/.piece" 2>/dev/null)
      if [ -n "$want" ] && [ "$want" = "$got" ] && [ "$(stat -f %z "$out/.piece")" = "$len" ]; then
        cat "$out/.piece" >> "$f.part"; ok=1; break
      fi
      echo "mtd$n $name @$off: try $try failed (device ${want:-?}, host ${got:-?})" >&2
      sleep 2
    done
    [ -n "$ok" ] || { echo "mtd$n $name: FAILED at offset $off" >&2; exit 1; }
  done
  sh_ "rm -f $TMP" >/dev/null
  rm -f "$out/.piece"
  mv "$f.part" "$f"
  echo "mtd$n $name: $size bytes, md5 $(md5 -q "$f")"
done <<< "$parts"

(cd "$out" && shasum -a 256 mtd*.bin > SHA256SUMS && cat SHA256SUMS)
