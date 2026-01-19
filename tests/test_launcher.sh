#!/bin/sh
# Tests for tools/device/v1-launcher, run on the host with a fake Rockbox.
#
#   sh tests/test_launcher.sh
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
  export RB_BIN=$T/rockbox RB_CARD=$T/card RB_CARD_WAIT=0 RB_STATE=$T/crashes \
         RB_REBOOT=$T/reboot RB_WINDOW=2 RB_MAX=3 RB_LOG=$T/log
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

[ $fails -eq 0 ] && echo "all passed" || { echo "$fails failed"; exit 1; }
