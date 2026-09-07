#!/bin/sh
# Builds the decoder test, makes a 3 s 44.1 kHz stereo FLAC and MP3 in a
# temporary directory (never on the SD card), and decodes both, plus WAV and
# AIFF in 16-bit, 24-bit and float.
set -eu
cd "$(dirname "$0")/.."
. tests/need_tools.sh
need_tools ffmpeg lame
make -s tests/test_decode

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=3:sample_rate=44100" \
    -ac 2 -c:a flac "$tmp/sine.flac"
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=3:sample_rate=44100" \
    -ac 2 -f wav "$tmp/sine.wav"
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=3:sample_rate=44100" \
    -ac 2 -c:a pcm_s24le "$tmp/sine24.wav"
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=3:sample_rate=44100" \
    -ac 2 -c:a pcm_f32le "$tmp/sinef.wav"
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=3:sample_rate=44100" \
    -ac 2 -c:a pcm_s16be "$tmp/sine.aiff"
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=3:sample_rate=44100" \
    -ac 2 -c:a pcm_s24be "$tmp/sine24.aiff"
lame -s 44.1 -b 192 -q 2 "$tmp/sine.wav" "$tmp/sine.mp3" 2>/dev/null

status=0
for f in "$tmp/sine.flac" "$tmp/sine.mp3" "$tmp/sine.wav" "$tmp/sine24.wav" \
    "$tmp/sinef.wav" "$tmp/sine.aiff" "$tmp/sine24.aiff"; do
    echo "== $(basename "$f")"
    ./tests/test_decode "$f" 3.0 || status=1
done
exit $status
