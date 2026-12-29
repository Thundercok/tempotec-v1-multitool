#!/bin/sh
# Live lab, the Mac's side: builds FILE.c each time it is saved and puts it on the V1, which
# runs it at once while Deck > Live lab is open there. Its words come back here. Ctrl-C ends.
#   sh lab/live.sh lab/examples/balls.c
#   sh lab/live.sh --once FILE.c      builds and sends it one time
set -u
once=; [ "${1:-}" = --once ] && { once=1; shift; }
[ -f "${1:-}" ] || { echo "usage: sh lab/live.sh [--once] FILE.c"; exit 2; }
src=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
here=$(cd "$(dirname "$0")" && pwd); root=$(dirname "$here")
tools=${V1_TOOLS:-$HOME/x-tools}; box=v1-live; out=$here/build
mkdir -p "$out"
stamp() { stat -f %m "$1" 2>/dev/null || stat -c %Y "$1"; }
quit() { [ -n "${tail_pid:-}" ] && kill "$tail_pid" 2>/dev/null; docker stop -t 1 $box >/dev/null 2>&1; exit 0; }
trap quit INT TERM

docker rm -f $box >/dev/null 2>&1
docker run -d --rm --init --name $box --cpus 1 --memory 512m -v "$root":/repo -v "$tools":/work -w /repo/lab \
  -e PATH=/work/v1/bin:/usr/bin:/bin v1-toolchain sleep 86400 >/dev/null || exit 1
cc="mipsel-linux-gnu-gcc -O2 -std=gnu99 -I/repo/lab -I/repo/player/src"
# Drawing, fonts and sound are one library that is sent once; a program is a few KB.
lib=build/libv1lab.so
docker exec $box sh -c "for f in ../player/src/gfx.c ../player/src/font_data.c v1lab.c v1lab.h; do [ $lib -nt \$f ] || rm -f $lib; done
  [ -f $lib ] || $cc -DPLAYER_DEVICE -fPIC -shared -o $lib ../player/src/gfx.c ../player/src/font_data.c v1lab.c -lasound -lm -lpthread" || quit
adb shell 'mkdir -p /tmp/lab' && adb push "$here/$lib" /tmp/lab/ >/dev/null || { echo "no V1 on the cable"; quit; }
send() {
  cp "$src" "$out/prog.c"
  if ! docker exec $box $cc -Wall -s -o build/run build/prog.c -Lbuild -lv1lab -lm -Wl,-rpath,/tmp/lab -Wl,--allow-shlib-undefined 2>"$out/errors"; then
    sed "s#build/prog.c#$(basename "$src")#" "$out/errors"; echo "-- not sent, the old one stays"; return
  fi
  sed "s#build/prog.c#$(basename "$src")#" "$out/errors"
  adb push "$out/run" /tmp/lab/run.new >/dev/null 2>&1 &&
  adb shell "echo '$(basename "$src" .c | tr -cd 'A-Za-z0-9 _.-')' > /tmp/lab/name; chmod 755 /tmp/lab/run.new; mv /tmp/lab/run.new /tmp/lab/run" &&
  echo "-- $(date +%H:%M:%S) sent"
}
send
[ -n "$once" ] && quit
adb shell 'touch /tmp/lab/log; tail -n 0 -F /tmp/lab/log 2>/dev/null | while read -r l; do case $l in *"no version information"*) ;; *) echo "$l";; esac; done' & tail_pid=$!
was=$(stamp "$src")
while sleep 0.3; do
  now=$(stamp "$src" 2>/dev/null) || continue
  [ "$now" = "$was" ] || { was=$now; send; }
done
