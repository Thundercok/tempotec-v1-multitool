#!/bin/sh
# Builds the decoder test, makes a 3 s 44.1 kHz stereo FLAC and MP3 in a
# temporary directory (never on the SD card), and decodes both.
set -eu
cd "$(dirname "$0")/.."
make -s tests/test_decode

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=3:sample_rate=44100" \
    -ac 2 -c:a flac "$tmp/sine.flac"
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=3:sample_rate=44100" \
    -ac 2 -f wav "$tmp/sine.wav"
lame -s 44.1 -b 192 -q 2 "$tmp/sine.wav" "$tmp/sine.mp3" 2>/dev/null

status=0
for f in "$tmp/sine.flac" "$tmp/sine.mp3"; do
    echo "== $(basename "$f")"
    ./tests/test_decode "$f" 3.0 || status=1
done
exit $status
