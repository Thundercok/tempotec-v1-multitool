#!/bin/sh
# Builds the UI render check, makes a small card tree of generated audio in a
# temporary directory (never on the SD card), runs the screens, and writes PNGs.
# Prints the output folder so the screens can be looked at.
set -eu
cd "$(dirname "$0")/.."
. tests/need_tools.sh
need_tools ffmpeg lame python3
python3 -c 'import PIL' 2>/dev/null || {
    echo "run_ui.sh: python3 module PIL missing (apt install python3-pil, or pip install pillow)" >&2; exit 2; }
make -s tests/render_ui

tmp=$(mktemp -d)
keep=${KEEP:-}
trap '[ -n "$keep" ] || rm -rf "$tmp"' EXIT

card=$tmp/card
out=$tmp/out
mkdir -p "$card/Album One" "$card/Album Two" "$out"
# What a computer leaves on a card: never listed, so the folder counts stay.
mkdir -p "$card/System Volume Information" "$card/FOUND.000"
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=5:sample_rate=44100" \
    -ac 2 -c:a flac -metadata title="A Sine Tone" -metadata artist="Test Band" \
    -metadata genre="Ambient" "$card/Album One/01 Sine.flac"
ffmpeg -v error -f lavfi -i "sine=frequency=660:duration=5:sample_rate=44100" \
    -ac 2 -f wav "$tmp/tone.wav"
lame -s 44.1 -b 192 -q 2 --id3v2-only --tt "Tone E660" --ta "Test Band" "$tmp/tone.wav" "$card/Album One/02 Tone.mp3" 2>/dev/null
ffmpeg -v error -f lavfi -i "sine=frequency=330:duration=5:sample_rate=44100" \
    -ac 2 -c:a flac "$card/Album Two/Long Name Track That Goes On And On.flac"
# One track by three artists, for the artist split.
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=2:sample_rate=44100" \
    -ac 2 -c:a flac -metadata title="Duet" -metadata artist="Test Band & Guest feat. Third" \
    -metadata album="Duets" -metadata track=1 -metadata album_artist="Test Band" \
    -metadata genre="Pop" "$card/Album Two/Duet.flac"
# Track 2 of the same album; its file name sorts first, the track number puts it second.
ffmpeg -v error -f lavfi -i "sine=frequency=550:duration=2:sample_rate=44100" \
    -ac 2 -c:a flac -metadata title="Second Song" -metadata artist="Test Band" \
    -metadata album="Duets" -metadata track=2 -metadata album_artist="Test Band" \
    -metadata genre="Pop" "$card/Album Two/A Second.flac"
mkdir -p "$card/Sơn Tùng M-TP"
ffmpeg -v error -f lavfi -i "sine=frequency=550:duration=5:sample_rate=44100" \
    -ac 2 -c:a flac -metadata title="Nơi này có anh (Acoustic Version)" -metadata artist="Sơn Tùng M-TP" \
    -metadata album="m-tp M-TP" -metadata genre="V-Pop" "$card/Sơn Tùng M-TP/01 Nơi này có anh.flac"
# A decomposed (NFD) name, as macOS writes them.
cp "$card/Album Two/Long Name Track That Goes On And On.flac" "$card/Sơn Tùng M-TP/$(printf '02 Ca\314\201i gi\314\200 thi\314\200 t.flac')"
echo "not music" > "$card/readme.txt"
# Covers: a baseline cover.jpg (ffmpeg writes baseline 4:2:0), and a
# corrupt folder.jpg the player refuses. Not tracks: counts stay the same.
ffmpeg -v error -f lavfi -i "testsrc2=size=300x300:rate=1" -frames:v 1 -q:v 3 "$card/Album One/cover.jpg"
printf 'not a jpeg' > "$card/Sơn Tùng M-TP/folder.jpg"
# Lyrics beside 01 Sine (5 s), and a playlist (neither is a track).
printf '[ti:A Sine Tone]\r\n[00:00.00]First line\r\n[00:01.50]Second line here\r\n[00:03.00]Third and a much longer line that has to wrap onto the next row\r\n' \
    > "$card/Album One/01 Sine.lrc"
printf '#EXTM3U\r\n#EXTINF:5,Test Band - A Sine Tone\r\n..\\Album One\\01 Sine.flac\r\nDuet.flac\r\nmissing.flac\r\n' \
    > "$card/Album Two/Mix.m3u"

status=0
# ReplayGain, outside the card so the library counts stay the same.
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=2:sample_rate=44100" \
    -ac 2 -c:a flac -metadata "REPLAYGAIN_TRACK_GAIN=-6.54 dB" \
    -metadata "REPLAYGAIN_ALBUM_GAIN=-8.00 dB" "$tmp/rg.flac"
# Crossfeed: 100 Hz in the left only, outside the card too.
ffmpeg -v error -f lavfi -i "sine=frequency=100:duration=4:sample_rate=44100" \
    -af "pan=stereo|c0=c0|c1=0*c0" -c:a flac "$tmp/xf.flac"
RG_FILE="$tmp/rg.flac" XF_FILE="$tmp/xf.flac" ./tests/render_ui "$card" "$out" || status=1
python3 tests/raw_to_png.py 240 320 "$out"/*.raw >/dev/null
python3 tests/check_layout.py "$out" || status=1
ls "$out"/*.png
echo "screens: $out"
exit $status
