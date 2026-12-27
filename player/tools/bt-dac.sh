#!/bin/sh
# bt-dac.sh: TempoTec V1 as a Bluetooth A2DP sink (phone -> V1 DAC).
#
#   bt-dac.sh start [--take]   receive A2DP and play it on the V1's DAC
#   bt-dac.sh status           what runs, what is connected, what the DAC gets
#   bt-dac.sh stop             undo start (the stock A2DP source comes back)
#
# Stage 1 of Bluetooth DAC mode (docs/bt-dac.md): a manual test from
# `adb shell`. Pairing still needs an agent; see docs/bt-dac.md.
#
# Facts this relies on (probes on the V1, 2026-12-14): BlueZ 5.54 bluetoothd
# runs; bluealsa v4.1.1 lists the a2dp-sink profile; the stock instance is
# `bluealsa -p a2dp-source --a2dp-volume`; hci0 is DOWN and Powered: no until
# something powers it; card 0 has one playback subdevice, so whoever holds it
# (usually our player) must let go first. Each one is checked again at run time.
#
# Written for BusyBox ash. Everything it changes is gone after `adb reboot`.

set -u

STATE=${BT_DAC_STATE:-/tmp/bt-dac}
PROC=${BT_DAC_PROC:-/proc}
HCI=${BT_DAC_HCI:-hci0}
PCM=${BT_DAC_PCM:-plughw:0,0}
CARD=${BT_DAC_CARD:-0}
# The V1 kernel has no /proc/asound, so the holder is found by who has this open.
PCM_DEV=${BT_DAC_PCM_DEV:-/dev/snd/pcmC${CARD}D0p}
CODECS=${BT_DAC_CODECS-SBC AAC aptX aptX-HD LDAC}
# Empty by default: the V1's D-Bus policy lets a second bluealsa own
# org.bluealsa.<suffix> but not receive calls, so bluealsa-aplay cannot open the
# PCM (docs/bt-dac.md). Set BT_DAC_DBUS_SUFFIX=sink to run beside the stock source.
SUFFIX=${BT_DAC_DBUS_SUFFIX-}
PLAYER_COMM=${BT_DAC_PLAYER_COMM:-player}
SETTLE=${BT_DAC_SETTLE:-2}
# "Output Port Switch" boots at 0 and the V1 restarted during playback while it
# was 0 (player/src/audio.c); 2 = headset, as the player sets it.
PORT_HEADSET=2

log() { echo "bt-dac: $*"; }
warn() { echo "bt-dac: warning: $*" >&2; }
die() { echo "bt-dac: error: $*" >&2; exit 1; }

cmdline_of() {   # $1 pid -> its argv joined by spaces, empty if gone
    [ -r "$PROC/$1/cmdline" ] || return 1
    tr '\000' ' ' < "$PROC/$1/cmdline" 2>/dev/null
}

comm_of() {
    cat "$PROC/$1/comm" 2>/dev/null
}

alive() {        # $1 pid; a zombie (exited, not reaped yet) counts as gone
    [ -n "$1" ] && kill -0 "$1" 2>/dev/null || return 1
    s=$(sed -n 's/^State:[[:space:]]*\(.\).*/\1/p' "$PROC/$1/status" 2>/dev/null)
    [ "$s" != Z ]
}

# Pids of bluealsa (the daemon, not bluealsa-aplay/-cli) whose argv has $1.
bluealsa_pids() {
    for d in "$PROC"/[0-9]*; do
        p=${d##*/}
        c=$(cmdline_of "$p") || continue
        case " $c" in
            *"/bluealsa "*"$1"*|*" bluealsa "*"$1"*) echo "$p" ;;
        esac
    done
}

# Wait up to $2 seconds for pid $1 to exit; TERM first, KILL at the end.
stop_pid() {
    p=$1
    n=${2:-3}
    alive "$p" || return 0
    kill "$p" 2>/dev/null
    while [ "$n" -gt 0 ] && alive "$p"; do
        sleep 1
        n=$((n - 1))
    done
    if alive "$p"; then
        kill -9 "$p" 2>/dev/null
        sleep 1
    fi
    ! alive "$p"
}

# Our own pid files: only trust them when the pid still runs what we started.
read_pid() {     # $1 name, $2 text its cmdline must contain
    f=$STATE/$1.pid
    [ -r "$f" ] || return 1
    p=$(cat "$f")
    c=$(cmdline_of "$p") || return 1
    case "$c" in *"$2"*) echo "$p" ;; *) return 1 ;; esac
}

# timeout(1) if BusyBox has it, in either syntax; otherwise run plainly.
with_timeout() {
    s=$1
    shift
    if timeout 1 true 2>/dev/null; then
        timeout "$s" "$@"
    elif timeout -t 1 true 2>/dev/null; then
        timeout -t "$s" "$@"
    else
        "$@"
    fi
}

btctl() {
    with_timeout 8 bluetoothctl "$@" 2>&1
}

powered() {      # prints yes/no, empty if bluetoothctl gave nothing
    btctl show | sed -n 's/^[[:space:]]*Powered: *//p' | head -n 1
}

mixer_set() {    # $1 control name, $2 value
    amixer -c "$CARD" cset name="$1" "$2" >/dev/null 2>&1
}

# Who holds the DAC's playback substream: the pid with PCM_DEV open (scans
# /proc/*/fd). Prints the owner pid, nothing if closed.
pcm_owner() {
    for f in "$PROC"/[0-9]*/fd/*; do
        [ "$(readlink "$f" 2>/dev/null)" = "$PCM_DEV" ] || continue
        o=${f#"$PROC"/}
        o=${o%%/*}
        if alive "$o"; then
            echo "$o"
            return 0
        fi
    done
    return 0
}

# Start bluealsa for the sink; $1 = D-Bus suffix (may be empty), rest = codecs.
# Returns 0 when the daemon is still alive after $SETTLE seconds.
try_sink() {
    sfx=$1
    shift
    set -- -p a2dp-sink
    [ -n "$sfx" ] && set -- "$@" -B "$sfx"
    for c in $try_codecs; do
        set -- "$@" -c "$c"
    done
    log "starting: bluealsa $*"
    echo "--- $(date) bluealsa $*" >> "$STATE/bluealsa.log"
    bluealsa "$@" < /dev/null >> "$STATE/bluealsa.log" 2>&1 &
    pid=$!
    sleep "$SETTLE"
    if alive "$pid"; then
        echo "$pid" > "$STATE/bluealsa.pid"
        echo "$sfx" > "$STATE/suffix"
        return 0
    fi
    warn "bluealsa exited at once; its log:"
    tail -n 5 "$STATE/bluealsa.log" >&2
    return 1
}

start_aplay() {
    sfx=$(cat "$STATE/suffix" 2>/dev/null)
    set --
    [ -n "$sfx" ] && set -- -B "$sfx"
    set -- "$@" -v -D "$PCM" 00:00:00:00:00:00
    log "starting: bluealsa-aplay $*"
    echo "--- $(date) bluealsa-aplay $*" >> "$STATE/aplay.log"
    bluealsa-aplay "$@" < /dev/null >> "$STATE/aplay.log" 2>&1 &
    pid=$!
    sleep "$SETTLE"
    alive "$pid" || {
        warn "bluealsa-aplay exited at once; its log:"
        tail -n 5 "$STATE/aplay.log" >&2
        return 1
    }
    echo "$pid" > "$STATE/aplay.pid"
}

stop_source() {
    for p in $(bluealsa_pids a2dp-source); do
        c=$(cmdline_of "$p")
        log "stopping stock A2DP source: pid $p ($c)"
        echo "$c" >> "$STATE/source.cmd"
        stop_pid "$p" 3 || die "pid $p did not stop"
    done
    sleep "$SETTLE"
    again=$(bluealsa_pids a2dp-source)
    if [ -n "$again" ]; then
        for p in $again; do
            pp=$(sed -n 's/^PPid:[[:space:]]*//p' "$PROC/$p/status" 2>/dev/null)
            warn "the A2DP source came back as pid $p (parent $pp: $(cmdline_of "$pp"))"
        done
        return 1
    fi
    return 0
}

cmd_start() {
    take=0
    [ "${1:-}" = "--take" ] && take=1

    for b in bluealsa bluealsa-aplay bluetoothctl amixer; do
        command -v "$b" >/dev/null 2>&1 || die "$b not found"
    done
    mkdir -p "$STATE" || die "cannot create $STATE"

    if p=$(read_pid bluealsa a2dp-sink); then
        log "already running (bluealsa pid $p)"
        cmd_status
        return 0
    fi
    rm -f "$STATE"/*.pid "$STATE/suffix" "$STATE/source.cmd" "$STATE/killed-player"

    # 1. The DAC must be free.
    owner=$(pcm_owner)
    if [ -n "$owner" ]; then
        oc=$(comm_of "$owner")
        if [ "$take" = 1 ] && [ "$oc" = "$PLAYER_COMM" ]; then
            log "stopping $oc (pid $owner), it holds the DAC; adb reboot brings it back"
            stop_pid "$owner" 3 || die "pid $owner did not stop"
            echo "$owner" > "$STATE/killed-player"
        elif [ "$take" = 1 ]; then
            die "the DAC is held by pid $owner ($oc), not by $PLAYER_COMM; not touching it"
        else
            die "the DAC is held by pid $owner ($oc); run 'bt-dac.sh start --take' to stop it"
        fi
        owner=$(pcm_owner)
        [ -z "$owner" ] || die "the DAC is still held by pid $owner ($(comm_of "$owner"))"
    fi

    # 2. The controller. Remember the power state so stop can put it back.
    was=$(powered)
    echo "${was:-unknown}" > "$STATE/powered-before"
    if [ "$was" != yes ]; then
        out=$(btctl power on)
        case "$out" in
            *succeeded*) ;;
            *)
                warn "bluetoothctl power on: $out"
                hciconfig "$HCI" up 2>/dev/null || true
                ;;
        esac
    fi
    [ "$(powered)" = yes ] || die "could not power $HCI (Powered: $(powered))"

    # 3. bluealsa as sink, in place of the stock source. With
    #    BT_DAC_DBUS_SUFFIX set, beside it first (own D-Bus name). All codecs first, bluealsa's own
    #    default set next.
    ok=1
    for try_codecs in "$CODECS" ""; do
        if [ -n "$SUFFIX" ] && try_sink "$SUFFIX"; then ok=0; break; fi
    done
    if [ "$ok" != 0 ]; then
        log "a second bluealsa beside the stock one did not stay up; replacing the stock one"
        stop_source || {
            cmd_stop
            die "something restarts the stock bluealsa; see the parent above"
        }
        for try_codecs in "$CODECS" ""; do
            if try_sink ""; then ok=0; break; fi
        done
    fi
    if [ "$ok" != 0 ]; then
        cmd_stop
        die "bluealsa -p a2dp-sink did not stay up; log in $STATE/bluealsa.log"
    fi

    # 4. The DAC, as the player sets it, then the playback client.
    mixer_set "DOP_EN" 0 || warn "could not set DOP_EN"
    mixer_set "Output Port Switch" "$PORT_HEADSET" || {
        cmd_stop
        die "could not set Output Port Switch; refusing to play with it unset"
    }
    mixer_set "Mute Output" 0 || warn "could not set Mute Output"
    start_aplay || {
        cmd_stop
        die "bluealsa-aplay did not stay up; log in $STATE/aplay.log"
    }

    # 5. Visible and pairable.
    btctl pairable on >/dev/null
    btctl discoverable on >/dev/null
    log "ready: pair \"$(btctl show | sed -n 's/^[[:space:]]*Alias: *//p' | head -n 1)\" from the phone (docs/bt-dac.md, Pairing)"
    cmd_status
}

cmd_status() {
    sink=$(read_pid bluealsa a2dp-sink || true)
    aplay=$(read_pid aplay bluealsa-aplay || true)
    sfx=$(cat "$STATE/suffix" 2>/dev/null)
    echo "sink bluealsa:  ${sink:-not running}${sfx:+ (D-Bus suffix $sfx)}"
    echo "bluealsa-aplay: ${aplay:-not running}"
    src=$(bluealsa_pids a2dp-source | tr '\n' ' ')
    echo "stock source:   ${src:-not running}"
    btctl show | grep -E "Powered|Discoverable:|Pairable|Audio Sink" | sed 's/^[[:space:]]*/controller:     /'
    if [ -n "$aplay" ]; then
        set --
        [ -n "$sfx" ] && set -- -B "$sfx"
        echo "connected:"
        with_timeout 5 bluealsa-aplay "$@" -L 2>&1 | sed 's/^/  /'
    fi
    owner=$(pcm_owner)
    if [ -n "$owner" ]; then
        echo "DAC:            held by pid $owner ($(comm_of "$owner"))"
    else
        echo "DAC:            closed"
    fi
    [ -r "$STATE/aplay.log" ] && { echo "aplay log (last 5):"; tail -n 5 "$STATE/aplay.log" | sed 's/^/  /'; }
    return 0
}

cmd_stop() {
    mkdir -p "$STATE" 2>/dev/null
    if p=$(read_pid aplay bluealsa-aplay); then
        log "stopping bluealsa-aplay (pid $p)"
        stop_pid "$p" 3
    fi
    if p=$(read_pid bluealsa a2dp-sink); then
        log "stopping sink bluealsa (pid $p)"
        stop_pid "$p" 3
    fi
    rm -f "$STATE/aplay.pid" "$STATE/bluealsa.pid" "$STATE/suffix"

    btctl discoverable off >/dev/null 2>&1
    btctl pairable off >/dev/null 2>&1      # nobody new pairs once DAC mode is off

    # The stock source, if start stopped it, with the argv it had.
    if [ -s "$STATE/source.cmd" ]; then
        src=$(bluealsa_pids a2dp-source | tr '\n' ' ')
        if [ -n "$src" ]; then
            log "stock A2DP source already running again (pid $src)"
        else
            c=$(head -n 1 "$STATE/source.cmd")
            log "restarting stock A2DP source: $c"
            # shellcheck disable=SC2086  # argv saved space-joined; it has no quoted parts
            $c < /dev/null >> "$STATE/bluealsa.log" 2>&1 &
        fi
    elif [ -e "$STATE/source.cmd" ]; then
        warn "source.cmd is empty; the stock A2DP source was not saved"
    fi
    rm -f "$STATE/source.cmd"

    if [ "$(cat "$STATE/powered-before" 2>/dev/null)" = no ]; then
        btctl power off >/dev/null 2>&1
    fi
    rm -f "$STATE/powered-before"

    if [ -s "$STATE/killed-player" ]; then
        log "the player was stopped by start --take: run 'adb reboot' to get it back"
    fi
    return 0
}

# Ignore HUP so the daemons outlive the adb shell that started them.
trap '' HUP

case "${1:-}" in
    start) shift; cmd_start "$@" ;;
    stop) cmd_stop ;;
    status) cmd_status ;;
    *)
        echo "usage: bt-dac.sh start [--take] | status | stop" >&2
        exit 2
        ;;
esac
