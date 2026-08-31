#!/bin/sh
# Reads title and artist from FLAC (Vorbis comments) and MP3 (ID3v2 and ID3v1)
# files made in a temporary directory.
set -eu
cd "$(dirname "$0")/.."
make -s tests/test_tags

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=1:sample_rate=44100" \
    -ac 2 -c:a flac -metadata title="Test Title" -metadata artist="Test Artist" \
    -metadata track="3/12" -metadata disc="2" "$tmp/a.flac"
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=1:sample_rate=44100" \
    -ac 2 -f wav "$tmp/s.wav"
lame -s 44.1 -b 128 -q 2 --id3v2-only --tt "Test Title" --ta "Test Artist" --tn 5/9 --tv TPOS=1 "$tmp/s.wav" "$tmp/v2.mp3" 2>/dev/null
lame -s 44.1 -b 128 -q 2 --id3v1-only --tt "Test Title" --ta "Test Artist" --tn 7 "$tmp/s.wav" "$tmp/v1.mp3" 2>/dev/null
lame -s 44.1 -b 128 -q 2 "$tmp/s.wav" "$tmp/none.mp3" 2>/dev/null
# Vietnamese text: FLAC (UTF-8) and ID3v2.3 (UTF-16, ffmpeg's default for non-Latin-1).
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=1:sample_rate=44100" \
    -ac 2 -c:a flac -metadata title="Nơi này có anh" -metadata artist="Sơn Tùng M-TP" "$tmp/vi.flac"
ffmpeg -v error -i "$tmp/s.wav" -c:a libmp3lame -id3v2_version 3 \
    -metadata title="Chạy ngay đi" -metadata artist="Sơn Tùng M-TP" "$tmp/vi.mp3"
# ReplayGain: Vorbis comments, ID3v2.3 and ID3v2.4 TXXX frames.
ffmpeg -v error -i "$tmp/s.wav" -c:a flac -metadata title="RG" -metadata artist="Test" \
    -metadata "REPLAYGAIN_TRACK_GAIN=-6.54 dB" -metadata "REPLAYGAIN_ALBUM_GAIN=+1.25 dB" "$tmp/rg.flac"
for v in 3 4; do
    ffmpeg -v error -i "$tmp/s.wav" -c:a libmp3lame -id3v2_version $v -metadata title="RG" \
        -metadata artist="Test" -metadata "REPLAYGAIN_TRACK_GAIN=-6.54 dB" \
        -metadata "REPLAYGAIN_ALBUM_GAIN=+1.25 dB" "$tmp/rg$v.mp3"
done

# A positive track gain (quiet master) and a negative album gain.
ffmpeg -v error -i "$tmp/s.wav" -c:a flac -metadata title="RG" -metadata artist="Test" \
    -metadata "REPLAYGAIN_TRACK_GAIN=+3.50 dB" -metadata "REPLAYGAIN_ALBUM_GAIN=-1.20 dB" "$tmp/rgpos.flac"
ffmpeg -v error -i "$tmp/s.wav" -c:a libmp3lame -id3v2_version 4 -metadata title="RG" \
    -metadata artist="Test" -metadata "REPLAYGAIN_TRACK_GAIN=3.50 dB" \
    -metadata "REPLAYGAIN_ALBUM_GAIN=-1.20 dB" "$tmp/rgpos.mp3"

status=0
RG="350 -120" ./tests/test_tags "$tmp/rgpos.flac" "RG" "Test" || status=1
RG="350 -120" ./tests/test_tags "$tmp/rgpos.mp3" "RG" "Test" || status=1
RG="-654 125" ./tests/test_tags "$tmp/rg.flac" "RG" "Test" || status=1
RG="-654 125" ./tests/test_tags "$tmp/rg3.mp3" "RG" "Test" || status=1
RG="-654 125" ./tests/test_tags "$tmp/rg4.mp3" "RG" "Test" || status=1
./tests/test_tags "$tmp/a.flac" "Test Title" "Test Artist" 3 2 || status=1
./tests/test_tags "$tmp/v2.mp3" "Test Title" "Test Artist" 5 1 || status=1
./tests/test_tags "$tmp/v1.mp3" "Test Title" "Test Artist" 7 || status=1
./tests/test_tags "$tmp/none.mp3" "" "" || status=1
./tests/test_tags "$tmp/vi.flac" "Nơi này có anh" "Sơn Tùng M-TP" || status=1
./tests/test_tags "$tmp/vi.mp3" "Chạy ngay đi" "Sơn Tùng M-TP" || status=1
exit $status
