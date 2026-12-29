#!/bin/sh
# Gets what the port needs and git does not hold.
#   sh doom/fetch.sh         doomgeneric (GPL-2.0) at the pinned commit
#   sh doom/fetch.sh --wad   and shareware Doom's game file, from Debian
set -eu
cd "$(dirname "$0")"
mkdir -p build
rev=e257a09527062bfb986b6e5e0780839b6cbd5b71
src=build/doomgeneric
if [ ! -d $src/.git ]; then
  git init -q $src
  git -C $src fetch -q --depth 1 https://github.com/ozkl/doomgeneric $rev
  git -C $src checkout -q FETCH_HEAD
fi
[ "$(git -C $src rev-parse HEAD)" = $rev ] || { echo "fetch: $src is not at $rev" >&2; exit 1; }
[ "${1:-}" = --wad ] || exit 0

sum() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
sum1() { if command -v sha1sum >/dev/null; then sha1sum "$1"; else shasum "$1"; fi | cut -d' ' -f1; }
deb=build/doom-wad.deb
curl -fsSL -o $deb https://deb.debian.org/debian/pool/non-free/d/doom-wad-shareware/doom-wad-shareware_1.9.fixed-5_all.deb
[ "$(sum $deb)" = 5802f176c0303e228095b5312def53de602781cf4c53e79842257484a0d9e938 ] || { echo "fetch: the package is another one" >&2; rm -f $deb; exit 1; }
part=$(ar t $deb | grep '^data.tar')
mkdir -p build/deb
ar p $deb "$part" > "build/deb/$part"
tar -xf "build/deb/$part" -C build/deb
find build/deb -name doom1.wad -type f -exec cp {} build/doom1.wad \;
rm -rf build/deb $deb
if [ "$(wc -c < build/doom1.wad | tr -d ' ')" != 4196020 ] || [ "$(sum1 build/doom1.wad)" != 5b2e249b9c5133ec987b3ea77596381dc0d6bc1d ]; then
  rm -f build/doom1.wad
  echo "fetch: doom1.wad is another one" >&2
  exit 1
fi
echo "doom/build/doom1.wad is there"
