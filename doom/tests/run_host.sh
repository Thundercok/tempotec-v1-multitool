#!/bin/sh
# Doom itself, without a screen, by tests/scripts. Pictures: OUT=folder.
cd "$(dirname "$0")/.." || exit 1
[ -f build/doom1.wad ] || { echo "SKIP: no build/doom1.wad (sh fetch.sh --wad)"; exit 0; }
[ -x build/v1doom_host ] || { echo "FAIL build/v1doom_host not found (make host)"; exit 1; }
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
out=${OUT:-$t}; fails=0
run() { DOOM_SCRIPT=$PWD/tests/scripts/$1.txt DOOM_OUT=$out ./build/v1doom_host build/doom1.wad "$t/$1" > "$t/$1.log" 2>&1; rc=$?; }
ok() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
state() { grep '^state=' "$t/$1.log" | sed -n "$2p"; }
f() { state "$1" "$2" | tr ' ' '\n' | sed -n "s/^$3=//p"; }
run boot
ok "boot: the title" '[ $rc -eq 0 ] && state boot 1 | grep -q DEMOSCREEN && [ "$(od -An -v -tx2 "$out/title.raw" | tr -s " " "\n" | sort -u | wc -l)" -gt 16 ]'
run play
ok "play: the first level" 'state play 1 | grep -q "state=LEVEL menu=0 e=1 m=1"'
ok "play: Prev fires one shot, and it is heard" '[ $(($(f play 1 ammo) - $(f play 2 ammo))) -eq 1 ] && [ "$(sed -n "s/^loud=//p" "$t/play.log" | tail -1)" -gt 1000 ]'
ok "play: the thumb walks" '[ "$(f play 2 x) $(f play 2 y)" != "$(f play 3 x) $(f play 3 y)" ]'
ok "play: Vol + takes another weapon, and back" '[ "$(f play 4 weapon)" != "$(f play 3 weapon)" ] && [ "$(f play 5 weapon)" = "$(f play 3 weapon)" ]'
ok "play: Next opens the menu" 'state play 6 | grep -q "menu=1"'
run save
ok "save: named after the level" '[ -f "$t/save/.savegame/doomsav0.dsg" ] && head -c 24 "$t/save/.savegame/doomsav0.dsg" | grep -aqi e1m1'
[ $fails -eq 0 ] || { tail -5 "$t"/*.log; grep -h "^state" "$t/play.log"; }
exit $fails
