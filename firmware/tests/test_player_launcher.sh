#!/bin/sh
# Tests for firmware/tools/device/v1-player-launcher, run on the host with a fake
# player and a fake mount.
#
#   sh firmware/tests/test_player_launcher.sh
here=$(cd "$(dirname "$0")" && pwd)
L=$here/../tools/device/v1-player-launcher
fails=0

# Fresh temp dir per case. The fake mount records its arguments and succeeds
# only for the filesystem type in $T/fs ("none" = nothing mounts).
setup() {
  T=$(mktemp -d)
  mkdir -p "$T/card"
  printf '#!/bin/sh\necho "$1" > %s/player_ran\n' "$T" > "$T/player"; chmod +x "$T/player"
  : > "$T/mounts"
  echo "$1" > "$T/fs"
  cat > "$T/mount" <<EOF
#!/bin/sh
echo "\$*" >> $T/mount_calls
[ "\$2" = "\$(cat $T/fs)" ]
EOF
  chmod +x "$T/mount"
  touch "$T/mmcblk0p1"
  export PL_BIN=$T/player PL_CARD=$T/card PL_CARD_WAIT=${2:-0} PL_LOG=$T/log \
         PL_MOUNTS=$T/mounts PL_MOUNT=$T/mount PL_DEVS="$T/mmcblk0p1 $T/mmcblk0"
}
run() { sh "$L" 2>/dev/null; }
calls() { wc -l < "$T/mount_calls" | tr -d ' '; }
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1 ($2)"; fails=$((fails + 1)); fi; }

setup vfat; run
check fat_card_mounts_first_try '[ "$(calls)" = 1 ] && grep -q "(vfat)" $T/log'
check player_gets_card '[ "$(cat $T/player_ran)" = "$T/card" ]'

setup exfat; run
check exfat_card_mounts_without_waiting '[ "$(calls)" = 2 ] && grep -q "exfat, rw,relatime,iocharset=utf8" $T/log'

setup none 2
start=$(date +%s); run; took=$(( $(date +%s) - start ))
check no_card_gives_up_after_wait '[ "$took" -ge 2 ] && grep -q "could not mount" $T/log'
check no_card_still_starts_player '[ -f $T/player_ran ]'

setup vfat
echo "/dev/x $T/card exfat rw 0 0" > "$T/mounts"; run
check mounted_card_is_left_alone '[ ! -f $T/mount_calls ] && grep -q "already mounted" $T/log'

setup vfat
rm "$T/player"; run
check missing_player_exits_cleanly '[ $? = 0 ] && grep -q "missing" $T/log'

[ "$fails" = 0 ] && echo "all passed" || { echo "$fails failed"; exit 1; }
