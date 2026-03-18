#!/bin/sh
# Reads title and artist from FLAC (Vorbis comments) and MP3 (ID3v2 and ID3v1)
# files made in a temporary directory.
set -eu
cd "$(dirname "$0")/.."
make -s tests/test_tags

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=1:sample_rate=44100" \
    -ac 2 -c:a flac -metadata title="Test Title" -metadata artist="Test Artist" "$tmp/a.flac"
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=1:sample_rate=44100" \
    -ac 2 -f wav "$tmp/s.wav"
lame -s 44.1 -b 128 -q 2 --id3v2-only --tt "Test Title" --ta "Test Artist" "$tmp/s.wav" "$tmp/v2.mp3" 2>/dev/null
lame -s 44.1 -b 128 -q 2 --id3v1-only --tt "Test Title" --ta "Test Artist" "$tmp/s.wav" "$tmp/v1.mp3" 2>/dev/null
lame -s 44.1 -b 128 -q 2 "$tmp/s.wav" "$tmp/none.mp3" 2>/dev/null

status=0
./tests/test_tags "$tmp/a.flac" "Test Title" "Test Artist" || status=1
./tests/test_tags "$tmp/v2.mp3" "Test Title" "Test Artist" || status=1
./tests/test_tags "$tmp/v1.mp3" "Test Title" "Test Artist" || status=1
./tests/test_tags "$tmp/none.mp3" "" "" || status=1
exit $status
