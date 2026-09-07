#!/bin/sh
# Host test for player/tools/bt-dac.sh with stub bluealsa, bluealsa-aplay,
# bluetoothctl, amixer and hciconfig. Real processes, real /proc; the DAC is a
# plain file, and "holding it" means a stub process has it open (as on the V1,
# which has no /proc/asound).
#
#   sh player/tests/test_bt_dac.sh [shell]     e.g. "busybox sh" (default sh)
# shellcheck disable=SC2319  # ok() takes the status of the test before it
set -u

SH=${1:-sh}
HERE=$(cd "$(dirname "$0")" && pwd)
SCRIPT=$HERE/../tools/bt-dac.sh
T=$(mktemp -d)
STUB=$T/bin
mkdir -p "$STUB"
pass=0
fail=0
BG=""

cleanup() {
    for p in $BG; do kill "$p" 2>/dev/null; done
    pkill -f "$STUB/" 2>/dev/null
    rm -rf "$T"
}
trap cleanup EXIT

stub() {   # $1 name, stdin = body
    { echo '#!/bin/sh'; cat; } > "$STUB/$1"
    chmod 755 "$STUB/$1"
}

stub bluealsa <<'EOF'
case " $* " in *" -B "*) [ "${STUB_NO_SUFFIX:-0}" = 1 ] && { echo "Couldn't acquire D-Bus name" >&2; exit 1; } ;; esac
case " $* " in *" -c LDAC "*) [ "${STUB_REJECT_CODECS:-0}" = 1 ] && { echo "Invalid BT audio codec: LDAC" >&2; exit 1; } ;; esac
echo "bluealsa $*" >> "$STUB_LOG"
while :; do sleep 1; done
EOF

stub bluealsa-aplay <<'EOF'
case " $* " in *" -L "*) echo "bluealsa:DEV=AA:BB:CC:DD:EE:FF,PROFILE=a2dp,SRV=org.bluealsa.sink"; echo "    A2DP (LDAC): S32_LE 2 channels 96000 Hz"; exit 0 ;; esac
[ "${STUB_APLAY_FAIL:-0}" = 1 ] && { echo "Couldn't open PCM" >&2; exit 1; }
echo "bluealsa-aplay $*" >> "$STUB_LOG"
while :; do sleep 1; done
EOF

stub bluetoothctl <<'EOF'
f=$STUB_BT
case "$*" in
    show) echo "Controller 4C:BC:98:B0:36:E3 (public)"; echo "	Name: BlueZ 5.54"; echo "	Alias: TempoTec V1"
          echo "	Powered: $(cat "$f")"; echo "	Discoverable: $(cat "$f.disc" 2>/dev/null || echo no)"; echo "	Pairable: yes" ;;
    "power on") echo yes > "$f"; echo "Changing power on succeeded" ;;
    "power off") echo no > "$f"; echo "Changing power off succeeded" ;;
    "discoverable on") echo yes > "$f.disc"; echo "Changing discoverable on succeeded" ;;
    "discoverable off") echo no > "$f.disc"; echo "Changing discoverable off succeeded" ;;
    *) echo "Changing $* succeeded" ;;
esac
echo "bluetoothctl $*" >> "$STUB_LOG"
EOF

stub amixer <<'EOF'
[ "${STUB_AMIXER_FAIL:-0}" = 1 ] && exit 1
echo "amixer $*" >> "$STUB_LOG"
EOF

stub hciconfig <<'EOF'
echo "hciconfig $*" >> "$STUB_LOG"
EOF

stub player <<'EOF'
exec 3<"$BT_DAC_PCM_DEV"
while :; do sleep 1 3<&-; done
EOF

export PATH="$STUB:$PATH"
export STUB_LOG="$T/calls.log" STUB_BT="$T/bt.power"
export BT_DAC_PCM_DEV="$T/pcmC0D0p"
: > "$BT_DAC_PCM_DEV"
export BT_DAC_SETTLE=1

reset() {
    for p in $BG; do kill "$p" 2>/dev/null; done
    BG=""
    pkill -f "$STUB/" 2>/dev/null
    sleep 1
    rm -rf "$T/state" "$STUB_LOG"
    : > "$STUB_LOG"
    echo no > "$STUB_BT"
    export BT_DAC_STATE="$T/state"
    unset BT_DAC_DBUS_SUFFIX STUB_NO_SUFFIX STUB_REJECT_CODECS STUB_AMIXER_FAIL STUB_APLAY_FAIL
}

hold_dac() {     # $1 pid; the process has to open the device itself
    sleep 1
}

start_source() {
    "$STUB/bluealsa" -p a2dp-source --a2dp-volume &
    BG="$BG $!"
    SRC=$!
    sleep 1
}

ok() {
    if [ "$1" = 0 ]; then
        pass=$((pass + 1)); echo "PASS $2"
    else
        fail=$((fail + 1)); echo "FAIL $2"; [ -n "${out:-}" ] && echo "$out" | sed 's/^/    /'
    fi
}

has() { case "$out" in *"$1"*) return 0 ;; esac; return 1; }
logged() { grep -q -- "$1" "$STUB_LOG"; }
running() { pgrep -f "$STUB/$1 $2" >/dev/null; }

run() { out=$($SH "$SCRIPT" "$@" 2>&1); rc=$?; }

# 1. usage
reset
run
[ "$rc" = 2 ] && has usage; ok $? "no argument prints usage, exit 2"

# 2. DAC held by the player, no --take: refuse, player untouched
reset
"$STUB/player" & PL=$!; BG="$BG $PL"
hold_dac "$PL"
run start
[ "$rc" != 0 ] && has "--take" && kill -0 "$PL" 2>/dev/null; ok $? "held DAC without --take refuses and names --take"
! running bluealsa "-p a2dp-sink"; ok $? "nothing started when the DAC is busy"

# 3. DAC held by something else, --take: refuse
reset
(exec 3<"$BT_DAC_PCM_DEV"; exec sleep 30) & OTHER=$!; BG="$BG $OTHER"
hold_dac "$OTHER"
run start --take
[ "$rc" != 0 ] && has "not touching" && kill -0 "$OTHER" 2>/dev/null; ok $? "--take never stops a process that is not the player"

# 4. full start --take beside the stock source (opt-in suffix), then stop
reset
export BT_DAC_DBUS_SUFFIX=sink
start_source
"$STUB/player" & PL=$!; BG="$BG $PL"
hold_dac "$PL"
run start --take
[ "$rc" = 0 ]; ok $? "start --take succeeds"
! kill -0 "$PL" 2>/dev/null; ok $? "the player holding the DAC was stopped"
logged "bluealsa -p a2dp-sink -B sink -c SBC -c AAC -c aptX -c aptX-HD -c LDAC"; ok $? "sink bluealsa with own D-Bus suffix and all codecs"
kill -0 "$SRC" 2>/dev/null; ok $? "stock source left running beside the sink"
logged "amixer -c 0 cset name=Output Port Switch 2"; ok $? "Output Port Switch set to headset before playback"
logged "bluealsa-aplay -B sink -v -D plughw:0,0 00:00:00:00:00:00"; ok $? "aplay on plughw:0,0, any device, same suffix"
[ "$(cat "$STUB_BT")" = yes ] && [ "$(cat "$STUB_BT.disc")" = yes ]; ok $? "controller powered and discoverable"
has "LDAC"; ok $? "status after start lists the connected PCM"
run start
[ "$rc" = 0 ] && has "already running"; ok $? "second start reports already running"
run stop
[ "$rc" = 0 ] && ! running bluealsa "-p a2dp-sink" && ! running bluealsa-aplay ""; ok $? "stop ends sink and aplay"
kill -0 "$SRC" 2>/dev/null; ok $? "stop leaves the stock source running"
[ "$(cat "$STUB_BT")" = no ] && [ "$(cat "$STUB_BT.disc")" = no ]; ok $? "stop restores power off and not discoverable"
has "adb reboot"; ok $? "stop says to reboot for the stopped player"

# 5. default: no suffix, the stock source is replaced
reset
start_source
run start
[ "$rc" = 0 ] && ! kill -0 "$SRC" 2>/dev/null; ok $? "default start replaces the stock source"
logged "bluealsa -p a2dp-sink -c SBC"; ok $? "default sink has no D-Bus suffix"
! logged "bluealsa -p a2dp-sink -B"; ok $? "default never tries a D-Bus suffix"
logged "bluealsa-aplay -v -D plughw:0,0"; ok $? "default aplay has no suffix"
run stop
sleep 1
running bluealsa "-p a2dp-source --a2dp-volume"; ok $? "stop restarts the stock source with its argv"

# 5b. opt-in suffix that cannot take its D-Bus name: replace the stock one
reset
export BT_DAC_DBUS_SUFFIX=sink
start_source
export STUB_NO_SUFFIX=1
run start
[ "$rc" = 0 ] && ! kill -0 "$SRC" 2>/dev/null; ok $? "suffix refused: falls back to replacing the stock source"
logged "bluealsa -p a2dp-sink -c SBC"; ok $? "sink without suffix after fallback"
run stop

# 6. codecs refused: bluealsa's defaults
reset
export STUB_REJECT_CODECS=1
run start
[ "$rc" = 0 ] && logged "bluealsa -p a2dp-sink$"; ok $? "retries without -c when a codec is refused"
run stop

# 7. something restarts the stock source: give up cleanly
reset
export STUB_NO_SUFFIX=1
( trap 'exit 0' TERM
  while :; do "$STUB/bluealsa" -p a2dp-source --a2dp-volume; sleep 0; done ) &
SUP=$!; BG="$BG $SUP"
sleep 1
run start
[ "$rc" != 0 ] && has "came back" && has "restarts"; ok $? "a respawned source is reported with its parent"
! running bluealsa "-p a2dp-sink"; ok $? "no sink left behind after the respawn failure"
kill "$SUP" 2>/dev/null

# 8. mixer refuses: do not play
reset
export STUB_AMIXER_FAIL=1
run start
[ "$rc" != 0 ] && has "Output Port Switch" && ! running bluealsa "-p a2dp-sink"; ok $? "no playback when Output Port Switch cannot be set"

# 9. aplay dies: clean up
reset
export STUB_APLAY_FAIL=1
run start
[ "$rc" != 0 ] && ! running bluealsa "-p a2dp-sink" && [ "$(cat "$STUB_BT")" = no ]; ok $? "aplay failure stops the sink and powers off again"

echo "$pass passed, $fail failed"
[ "$fail" = 0 ]
