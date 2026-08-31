#!/bin/sh
# Tests for firmware/tools/device/v1-launcher, run on the host with a fake Rockbox.
#
#   sh firmware/tests/test_launcher.sh
here=$(cd "$(dirname "$0")" && pwd)
L=$here/../tools/device/v1-launcher
fails=0

# Fresh temp dir per case: fake card, fake binary exiting with $1 after $2 s,
# fake reboot that records the call.
setup() {
  T=$(mktemp -d)
  mkdir -p "$T/card/.rockbox"
  printf '#!/bin/sh\nsleep %s\nexit %s\n' "$2" "$1" > "$T/rockbox"; chmod +x "$T/rockbox"
  printf '#!/bin/sh\ntouch %s/rebooted\n' "$T" > "$T/reboot"; chmod +x "$T/reboot"
  # Card already mounted unless a case says otherwise. The fake mount records
  # its arguments and exits with the code in $T/mount_rc.
  echo "/dev/x $T/card vfat rw 0 0" > "$T/mounts"
  echo 0 > "$T/mount_rc"
  printf '#!/bin/sh\necho "$*" >> %s/mount_calls\nexit $(cat %s/mount_rc)\n' "$T" "$T" > "$T/mount"
  chmod +x "$T/mount"
  touch "$T/mmcblk0p1"
  export RB_BIN=$T/rockbox RB_CARD=$T/card RB_CARD_WAIT=0 RB_STATE=$T/crashes \
         RB_REBOOT=$T/reboot RB_WINDOW=2 RB_MAX=3 RB_LOG=$T/log \
         RB_MOUNTS=$T/mounts RB_MOUNT=$T/mount RB_DEVS="$T/mmcblk0p1 $T/mmcblk0"
}
run() { rm -f "$T/rebooted"; sh "$L" 2>/dev/null; }
rebooted() { [ -f "$T/rebooted" ]; }
check() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1 ($2)"; fails=$((fails + 1)); fi; }

setup 0 0
echo 2 > "$RB_STATE"; run
check clean_exit_resets_counter 'rebooted && [ "$(cat $RB_STATE)" = 0 ]'

setup 1 0
run; check fast_failure_1_reboots 'rebooted && [ "$(cat $RB_STATE)" = 1 ]'
run; check fast_failure_2_reboots 'rebooted && [ "$(cat $RB_STATE)" = 2 ]'
run; check fast_failures_stop_rebooting '! rebooted && [ "$(cat $RB_STATE)" = 3 ]'

setup 1 3
echo 2 > "$RB_STATE"; run
check slow_failure_reboots 'rebooted && [ "$(cat $RB_STATE)" = 1 ]'

setup 0 0
rm "$RB_BIN"; run
check missing_binary_stops '! rebooted'

# Nothing mounts the card at boot except hiby_player, so the launcher must.
setup 0 0
: > "$RB_MOUNTS"; run
check mounts_card_when_unmounted 'grep -q "vfat.*$T/mmcblk0p1 $T/card" $T/mount_calls'

setup 0 0
run; check skips_mount_when_mounted '[ ! -f $T/mount_calls ]'

# Without the card Rockbox still starts (and the counter still works), so a
# dead card does not stop the V1 from booting.
setup 0 0
: > "$RB_MOUNTS"; echo 1 > "$T/mount_rc"; run
check mount_failure_still_starts 'rebooted && grep -q "could not mount" $RB_LOG'

[ $fails -eq 0 ] && echo "all passed" || { echo "$fails failed"; exit 1; }
