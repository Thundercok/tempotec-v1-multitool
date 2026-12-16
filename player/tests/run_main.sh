#!/bin/sh
# Start-up guards of src/main.c on a host build (no framebuffer here, so a
# player that gets past the guards stops at "cannot open /dev/fb0"):
# --help, an unknown option, and a second player while one holds the FIFO.
set -u
cd "$(dirname "$0")/.." || exit 1
make -s tests/player_host || exit 1
tmp=$(mktemp -d)
holder=
trap '[ -n "$holder" ] && kill "$holder" 2>/dev/null; rm -rf "$tmp"' EXIT
export PLAYER_CTL_FIFO="$tmp/v1ctl" PLAYER_CTL_STATE="$tmp/v1ctl.state" PLAYER_STATE_DIR="$tmp/state"
status=0
expect() { # want-exit, text in the output, name, command...
    want=$1; text=$2; what=$3; shift 3
    out=$("$@" 2>&1); got=$?
    if [ "$got" -eq "$want" ] && printf '%s' "$out" | grep -q -- "$text"; then
        echo "PASS $what"
    else
        echo "FAIL $what (exit $got, want $want; output: $out)"; status=1
    fi
}
expect 0 "Usage: player" "--help prints the usage" ./tests/player_host --help
expect 2 "unknown option" "an unknown option does not start a player" ./tests/player_host --version
expect 2 "extra argument" "a second argument does not start a player" ./tests/player_host "$tmp" extra
expect 1 "cannot open /dev/fb0" "no player running: start goes on to the screen" ./tests/player_host "$tmp"
# A stand-in player: holds the FIFO open read-write, as rc_server_open does.
mkfifo "$PLAYER_CTL_FIFO"
python3 -c 'import os,sys,time; os.open(sys.argv[1], os.O_RDWR); time.sleep(60)' "$PLAYER_CTL_FIFO" &
holder=$!
sleep 0.3
expect 3 "already running" "a running player stops a second one" ./tests/player_host "$tmp"
[ -p "$PLAYER_CTL_FIFO" ] && echo "PASS the first player keeps its FIFO" || { echo "FAIL the FIFO was replaced"; status=1; }
kill "$holder"; wait "$holder" 2>/dev/null; holder=
expect 1 "cannot open /dev/fb0" "a stale FIFO with no player does not block the start" ./tests/player_host "$tmp"
exit $status
