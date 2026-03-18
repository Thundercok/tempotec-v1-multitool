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

status=0
./tests/test_tags "$tmp/a.flac" "Test Title" "Test Artist" 3 2 || status=1
./tests/test_tags "$tmp/v2.mp3" "Test Title" "Test Artist" 5 1 || status=1
./tests/test_tags "$tmp/v1.mp3" "Test Title" "Test Artist" 7 || status=1
./tests/test_tags "$tmp/none.mp3" "" "" || status=1
./tests/test_tags "$tmp/vi.flac" "Nơi này có anh" "Sơn Tùng M-TP" || status=1
./tests/test_tags "$tmp/vi.mp3" "Chạy ngay đi" "Sơn Tùng M-TP" || status=1
exit $status
