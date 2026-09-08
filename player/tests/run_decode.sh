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

# 24-bit noise: FLAC and AIFF must give the WAV's samples, all 24 bits.
ffmpeg -v error -f lavfi -i "anoisesrc=r=96000:d=1:a=0.8:seed=1" -ac 2 -c:a pcm_s24le "$tmp/n.wav"
ffmpeg -v error -i "$tmp/n.wav" -c:a flac -sample_fmt s32 -bits_per_raw_sample 24 "$tmp/n.flac"
ffmpeg -v error -i "$tmp/n.wav" -c:a pcm_s24be "$tmp/n.aiff"

status=0
for f in n.flac n.aiff; do
    echo "== 24-bit $f"
    ./tests/test_decode --same "$tmp/n.wav" "$tmp/$f" || status=1
done
for f in "$tmp/sine.flac" "$tmp/sine.mp3" "$tmp/sine.wav" "$tmp/sine24.wav" \
    "$tmp/sinef.wav" "$tmp/sine.aiff" "$tmp/sine24.aiff"; do
    echo "== $(basename "$f")"
    ./tests/test_decode "$f" 3.0 || status=1
done
exit $status
