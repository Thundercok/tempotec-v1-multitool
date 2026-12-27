#!/bin/sh
# Reads title and artist from FLAC (Vorbis comments) and MP3 (ID3v2 and ID3v1)
# files made in a temporary directory.
set -eu
cd "$(dirname "$0")/.."
. tests/need_tools.sh
need_tools ffmpeg lame python3
make -s tests/test_tags

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=1:sample_rate=44100" \
    -ac 2 -c:a flac -metadata title="Test Title" -metadata artist="Test Artist" \
    -metadata track="3/12" -metadata disc="2" "$tmp/a.flac"
ffmpeg -v error -f lavfi -i "sine=frequency=440:duration=1:sample_rate=44100" \
    -ac 2 -f wav "$tmp/s.wav"
lame -s 44.1 -b 128 -q 2 --id3v2-only --tt "Test Title" --ta "Test Artist" --tn 5/9 --tv TPOS=1 "$tmp/s.wav" "$tmp/v2.mp3" 2>/dev/null
lame -s 44.1 -b 128 -q 2 "$tmp/s.wav" "$tmp/none.mp3" 2>/dev/null
# ID3v1.1 block appended by hand, so the case tests our reader and not lame:
# made with `lame --id3v1-only`, it failed in CI (lame 3.101, Ubuntu 26.04
# runner) and passed with lame 3.100.
python3 - "$tmp/none.mp3" "$tmp/v1.mp3" <<'PY'
import sys
pad = lambda s, n: s.encode("latin-1").ljust(n, b"\0")
tag = b"TAG" + pad("Test Title", 30) + pad("Test Artist", 30) + pad("", 30) + pad("", 4) \
    + pad("", 28) + b"\0" + bytes([7]) + bytes([255])
assert len(tag) == 128
open(sys.argv[2], "wb").write(open(sys.argv[1], "rb").read() + tag)
PY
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

# Genre, album artist and lyrics. ffmpeg writes MP3 lyrics as TXXX:USLT;
# the USLT frame (UTF-16, with a descriptor) and a numeric TCON are built by
# hand, as is an ID3v1 tag with a genre byte.
ffmpeg -v error -i "$tmp/s.wav" -c:a flac -metadata title=G -metadata artist=A \
    -metadata album_artist="Various Artists" -metadata genre=Jazz \
    -metadata "LYRICS=Line one
Line two" "$tmp/g.flac"
ffmpeg -v error -i "$tmp/s.wav" -c:a libmp3lame -id3v2_version 3 -metadata title=G \
    -metadata artist=A -metadata album_artist="Various Artists" -metadata genre=Jazz \
    -metadata "lyrics=Line one
Line two" "$tmp/g.mp3"
python3 - "$tmp/none.mp3" "$tmp/uslt.mp3" "$tmp/gv1.mp3" <<'PY'
import struct, sys
audio = open(sys.argv[1], "rb").read()
def frame(fid, body):
    return fid + struct.pack(">I", len(body)) + b"\0\0" + body
text = lambda s: b"\0" + s.encode("latin-1")
uslt = b"\x01" + b"eng" + "desc".encode("utf-16") + b"\0\0" + "Dòng một\r\nDòng hai".encode("utf-16")
body = frame(b"TIT2", text("U")) + frame(b"TPE1", text("A")) + frame(b"TCON", text("(17)")) + \
       frame(b"TXXX", text("LYRICS") + b"\0" + b"stale") + frame(b"USLT", uslt) + b"\0" * 32
size = len(body)
ss = bytes([(size >> 21) & 127, (size >> 14) & 127, (size >> 7) & 127, size & 127])
open(sys.argv[2], "wb").write(b"ID3\3\0\0" + ss + body + audio)
f = lambda s, n: s.encode("latin-1")[:n].ljust(n, b"\0")
v1 = b"TAG" + f("V", 30) + f("A", 30) + f("", 30) + f("", 4) + f("", 28) + b"\0\1" + bytes([0])
open(sys.argv[3], "wb").write(audio + v1)
PY

# A 300 KiB picture before the title and lyrics: both must still be read.
python3 - "$tmp/bigpic.mp3" <<'PY'
import struct, sys
def frame(fid, body):
    return fid + struct.pack(">I", len(body)) + b"\0\0" + body
def syncsafe(n):
    return bytes([(n >> 21) & 127, (n >> 14) & 127, (n >> 7) & 127, n & 127])
pic = frame(b"APIC", b"\0image/jpeg\0\3\0" + b"\xff" * (300 * 1024))
body = pic + frame(b"TIT2", b"\0Big Cover") + frame(b"TPE1", b"\0Test") + \
    frame(b"USLT", b"\0eng\0Big lyrics")
open(sys.argv[1], "wb").write(b"ID3\3\0\0" + syncsafe(len(body)) + body + b"\xff\xfb" + b"\0" * 400)
PY

status=0
GENRE=Jazz AARTIST="Various Artists" LYRICS='Line one\nLine two' \
    ./tests/test_tags "$tmp/g.flac" G A || status=1
GENRE=Jazz AARTIST="Various Artists" LYRICS='Line one\nLine two' \
    ./tests/test_tags "$tmp/g.mp3" G A || status=1
GENRE=Rock AARTIST="" LYRICS='Dòng một\nDòng hai' ./tests/test_tags "$tmp/uslt.mp3" U A || status=1
GENRE=Blues ./tests/test_tags "$tmp/gv1.mp3" V A 1 || status=1
GENRE="" AARTIST="" ./tests/test_tags "$tmp/a.flac" "Test Title" "Test Artist" 3 2 || status=1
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
LYRICS='Big lyrics' ./tests/test_tags "$tmp/bigpic.mp3" "Big Cover" "Test" || status=1
exit $status
