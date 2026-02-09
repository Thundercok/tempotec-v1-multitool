#!/bin/sh
# Builds the UI render check, makes a small card tree of generated audio in a
# temporary directory (never on the SD card), runs the screens, and writes PNGs.
# Prints the output folder so the screens can be looked at.
set -eu
cd "$(dirname "$0")/.."
make -s tests/render_ui

tmp=$(mktemp -d)
keep=${KEEP:-}
trap '[ -n "$keep" ] || rm -rf "$tmp"' EXIT

card=$tmp/card
out=$tmp/out
mkdir -p "$card/Album One" "$card/Album Two" "$out"
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=5:sample_rate=44100" \
    -ac 2 -c:a flac -metadata title="A Sine Tone" -metadata artist="Test Band" \
    "$card/Album One/01 Sine.flac"
ffmpeg -v error -f lavfi -i "sine=frequency=660:duration=5:sample_rate=44100" \
    -ac 2 -f wav "$tmp/tone.wav"
lame -s 44.1 -b 192 -q 2 --id3v2-only --tt "Tone E660" --ta "Test Band" "$tmp/tone.wav" "$card/Album One/02 Tone.mp3" 2>/dev/null
ffmpeg -v error -f lavfi -i "sine=frequency=330:duration=5:sample_rate=44100" \
    -ac 2 -c:a flac "$card/Album Two/Long Name Track That Goes On And On.flac"
# One track by three artists, for the artist split.
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=2:sample_rate=44100" \
    -ac 2 -c:a flac -metadata title="Duet" -metadata artist="Test Band & Guest feat. Third" \
    -metadata album="Duets" -metadata track=1 "$card/Album Two/Duet.flac"
# Track 2 of the same album; its file name sorts first, the track number puts it second.
ffmpeg -v error -f lavfi -i "sine=frequency=550:duration=2:sample_rate=44100" \
    -ac 2 -c:a flac -metadata title="Second Song" -metadata artist="Test Band" \
    -metadata album="Duets" -metadata track=2 "$card/Album Two/A Second.flac"
mkdir -p "$card/Sơn Tùng M-TP"
ffmpeg -v error -f lavfi -i "sine=frequency=550:duration=5:sample_rate=44100" \
    -ac 2 -c:a flac -metadata title="Nơi này có anh (Acoustic Version)" -metadata artist="Sơn Tùng M-TP" \
    -metadata album="m-tp M-TP" "$card/Sơn Tùng M-TP/01 Nơi này có anh.flac"
# A decomposed (NFD) name, as macOS writes them.
cp "$card/Album Two/Long Name Track That Goes On And On.flac" "$card/Sơn Tùng M-TP/$(printf '02 Ca\314\201i gi\314\200 thi\314\200 t.flac')"
echo "not music" > "$card/readme.txt"

status=0
# ReplayGain, outside the card so the library counts stay the same.
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=2:sample_rate=44100" \
    -ac 2 -c:a flac -metadata "REPLAYGAIN_TRACK_GAIN=-6.54 dB" \
    -metadata "REPLAYGAIN_ALBUM_GAIN=-8.00 dB" "$tmp/rg.flac"
RG_FILE="$tmp/rg.flac" ./tests/render_ui "$card" "$out" || status=1
python3 tests/raw_to_png.py 240 320 "$out"/*.raw >/dev/null
ls "$out"/*.png
echo "screens: $out"
exit $status
