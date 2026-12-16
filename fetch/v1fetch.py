#!/usr/bin/env python3
"""Fetch lyrics and album covers for the music on a V1 card.

Runs on the computer with the card mounted (USB storage or a card reader).
Lyrics come from LRCLIB and are written as Song.lrc beside Song.flac, which
the player reads. Covers come from the Cover Art Archive (release found by
MusicBrainz tags or a MusicBrainz search) and are written as cover.jpg in
the album folder. Audio files are never changed.

Python 3.8 or newer, standard library only.
"""

import argparse
import collections
import json
import os
import re
import struct
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

VERSION = "1.0"
USER_AGENT = ("tempotec-v1-multitool-fetch/%s "
              "( https://github.com/Thundercok/tempotec-v1-multitool )" % VERSION)
LRCLIB = "https://lrclib.net"
MUSICBRAINZ = "https://musicbrainz.org"
COVERART = "https://coverartarchive.org"

AUDIO_EXT = (".flac", ".mp3")
COVER_NAMES = ("cover", "folder", "front", "album", "albumart", "albumartsmall")
COVER_EXT = (".jpg", ".jpeg", ".png")


# ---- tags ----------------------------------------------------------------

class Track(object):
    def __init__(self, path):
        self.path = path
        self.title = ""
        self.artist = ""
        self.album = ""
        self.albumartist = ""
        self.duration = 0.0          # seconds, 0 when unknown
        self.lyrics = False          # lyrics tag in the file
        self.picture = False         # picture in the file
        self.mb_album = ""           # MusicBrainz release id
        self.mb_group = ""           # MusicBrainz release group id


def _decode(enc, data):
    """ID3 text by its encoding byte: 0 Latin-1, 1 UTF-16 BOM, 2 UTF-16BE, 3 UTF-8."""
    try:
        if enc == 0:
            s = data.decode("latin-1")
        elif enc == 1:
            s = data.decode("utf-16") if len(data) >= 2 else ""
        elif enc == 2:
            s = data.decode("utf-16-be")
        else:
            s = data.decode("utf-8", "replace")
    except UnicodeDecodeError:
        s = data.decode("latin-1")
    return s.rstrip("\x00").split("\x00")[0].strip()   # v2.4 lists: the first value


def _split_terminated(enc, data):
    """Split an ID3 field at its encoded NUL: (head bytes, rest bytes)."""
    if enc in (1, 2):
        i = 0
        while i + 1 < len(data):
            if data[i] == 0 and data[i + 1] == 0:
                return data[:i], data[i + 2:]
            i += 2
        return data, b""
    i = data.find(b"\x00")
    return (data, b"") if i < 0 else (data[:i], data[i + 1:])


def _syncsafe(b):
    return (b[0] << 21) | (b[1] << 14) | (b[2] << 7) | b[3]


def read_flac(path, t):
    with open(path, "rb") as f:
        if f.read(4) != b"fLaC":
            return False
        while True:
            h = f.read(4)
            if len(h) < 4:
                break
            last, kind = h[0] & 0x80, h[0] & 0x7F
            size = (h[1] << 16) | (h[2] << 8) | h[3]
            body = f.read(size)
            if len(body) < size:
                break
            if kind == 0 and size >= 18:
                rate = (body[10] << 12) | (body[11] << 4) | (body[12] >> 4)
                total = ((body[13] & 0x0F) << 32) | struct.unpack(">I", body[14:18])[0]
                if rate:
                    t.duration = total / float(rate)
            elif kind == 4:
                _vorbis(body, t)
            elif kind == 6:
                t.picture = True
            if last:
                break
    return True


def _vorbis(body, t):
    try:
        n = struct.unpack("<I", body[:4])[0]
        p = 4 + n
        count = struct.unpack("<I", body[p:p + 4])[0]
        p += 4
        for _ in range(min(count, 10000)):
            ln = struct.unpack("<I", body[p:p + 4])[0]
            p += 4
            item = body[p:p + ln].decode("utf-8", "replace")
            p += ln
            if "=" not in item:
                continue
            k, v = item.split("=", 1)
            k = k.upper()
            v = v.strip()
            if k == "TITLE" and not t.title:
                t.title = v
            elif k == "ARTIST" and not t.artist:
                t.artist = v
            elif k == "ALBUM" and not t.album:
                t.album = v
            elif k in ("ALBUMARTIST", "ALBUM ARTIST") and not t.albumartist:
                t.albumartist = v
            elif k in ("LYRICS", "UNSYNCEDLYRICS") and v:
                t.lyrics = True
            elif k == "MUSICBRAINZ_ALBUMID" and not t.mb_album:
                t.mb_album = v
            elif k == "MUSICBRAINZ_RELEASEGROUPID" and not t.mb_group:
                t.mb_group = v
    except (struct.error, IndexError):
        pass


ID3_FRAMES = {
    "TIT2": "title", "TT2": "title", "TPE1": "artist", "TP1": "artist",
    "TALB": "album", "TAL": "album", "TPE2": "albumartist", "TP2": "albumartist",
}

# MPEG bitrates (kbit/s) and sample rates for the duration of an MP3.
_BR = {
    (1, 1): [0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448],
    (1, 2): [0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384],
    (1, 3): [0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320],
    (2, 1): [0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256],
    (2, 2): [0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160],
    (2, 3): [0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160],
}
_SR = {1: [44100, 48000, 32000], 2: [22050, 24000, 16000], 25: [11025, 12000, 8000]}


def read_mp3(path, t):
    size = os.path.getsize(path)
    with open(path, "rb") as f:
        head = f.read(10)
        audio_start = 0
        if len(head) == 10 and head[:3] == b"ID3" and head[3] in (2, 3, 4):
            tag_size = _syncsafe(head[6:10])
            body = f.read(tag_size)
            audio_start = 10 + tag_size + (10 if head[5] & 0x10 else 0)
            _id3v2(head[3], head[5], body, t)
        f.seek(audio_start)
        _mp3_duration(f.read(4096), size - audio_start, t)
        if size >= 128 and not (t.title and t.artist):
            f.seek(size - 128)
            v1 = f.read(128)
            if v1[:3] == b"TAG":
                def s(b):
                    return b.split(b"\x00")[0].decode("latin-1").strip()
                t.title = t.title or s(v1[3:33])
                t.artist = t.artist or s(v1[33:63])
                t.album = t.album or s(v1[63:93])
    return True


def _id3v2(ver, flags, body, t):
    if flags & 0x80 and ver < 4:           # whole-tag unsynchronisation
        body = body.replace(b"\xff\x00", b"\xff")
    p = 0
    if flags & 0x40 and ver >= 3 and len(body) >= 4:   # extended header
        p = (_syncsafe(body[:4]) if ver == 4 else struct.unpack(">I", body[:4])[0] + 4)
    idlen, hlen = (3, 6) if ver == 2 else (4, 10)
    while p + hlen <= len(body):
        fid = body[p:p + idlen]
        if not fid.strip(b"\x00"):
            break
        if ver == 2:
            fsize = (body[p + 3] << 16) | (body[p + 4] << 8) | body[p + 5]
            fflags = 0
        elif ver == 4:
            fsize = _syncsafe(body[p + 4:p + 8])
            fflags = body[p + 9]
        else:
            fsize = struct.unpack(">I", body[p + 4:p + 8])[0]
            fflags = 0
        data = body[p + hlen:p + hlen + fsize]
        p += hlen + fsize
        if fsize <= 0 or len(data) < fsize:
            break
        if ver == 4 and fflags & 0x02:      # frame-level unsynchronisation
            data = data.replace(b"\xff\x00", b"\xff")
        if ver == 4 and fflags & 0x01 and len(data) >= 4:   # data length indicator
            data = data[4:]
        name = fid.decode("latin-1")
        if name in ID3_FRAMES and data:
            attr = ID3_FRAMES[name]
            if not getattr(t, attr):
                setattr(t, attr, _decode(data[0], data[1:]))
        elif name in ("USLT", "ULT") and len(data) > 4:
            enc = data[0]
            _desc, text = _split_terminated(enc, data[4:])
            if _decode(enc, text):
                t.lyrics = True
        elif name in ("TXXX", "TXX") and data:
            enc = data[0]
            desc, val = _split_terminated(enc, data[1:])
            d = _decode(enc, desc).upper()
            v = _decode(enc, val)
            if d in ("LYRICS", "UNSYNCEDLYRICS", "USLT") and v:
                t.lyrics = True
            elif d == "MUSICBRAINZ ALBUM ID" and not t.mb_album:
                t.mb_album = v
            elif d == "MUSICBRAINZ RELEASE GROUP ID" and not t.mb_group:
                t.mb_group = v
        elif name in ("APIC", "PIC"):
            t.picture = True
        elif name == "TLEN" and data and not t.duration:
            ms = _decode(data[0], data[1:])
            if ms.isdigit() and int(ms) > 0:
                t.duration = int(ms) / 1000.0


def _mp3_duration(buf, audio_bytes, t):
    """Duration from the Xing/Info or VBRI header, else from the first
    frame's bitrate (right for CBR). Keeps a TLEN duration if there is one."""
    i = 0
    while i + 4 <= len(buf):
        if buf[i] == 0xFF and (buf[i + 1] & 0xE0) == 0xE0:
            h = struct.unpack(">I", buf[i:i + 4])[0]
            vbits = (h >> 19) & 3
            layer = 4 - ((h >> 17) & 3)
            bri = (h >> 12) & 15
            sri = (h >> 10) & 3
            if vbits != 1 and layer != 4 and bri not in (0, 15) and sri != 3:
                break
        i += 1
    else:
        return
    version = {3: 1, 2: 2, 0: 25}[vbits]
    rate = _SR[version][sri]
    kbps = _BR[(1 if version == 1 else 2, layer)][bri]
    mono = ((h >> 6) & 3) == 3
    if layer == 1:
        spf = 384
    elif layer == 3 and version != 1:
        spf = 576
    else:
        spf = 1152
    side = (17 if mono else 32) if version == 1 else (9 if mono else 17)
    for off in (i + 4 + side, i + 4 + 32):
        tag = buf[off:off + 4]
        if tag in (b"Xing", b"Info") and len(buf) >= off + 12:
            fl = struct.unpack(">I", buf[off + 4:off + 8])[0]
            if fl & 1:
                frames = struct.unpack(">I", buf[off + 8:off + 12])[0]
                if frames:
                    t.duration = frames * spf / float(rate)
                    return
    vb = buf[i + 4 + 32:i + 4 + 32 + 18]
    if vb[:4] == b"VBRI" and len(vb) >= 18:
        frames = struct.unpack(">I", vb[14:18])[0]
        if frames:
            t.duration = frames * spf / float(rate)
            return
    if not t.duration and kbps:
        t.duration = audio_bytes * 8 / (kbps * 1000.0)


def read_track(path):
    t = Track(path)
    try:
        if path.lower().endswith(".flac"):
            read_flac(path, t)
        else:
            read_mp3(path, t)
    except (OSError, struct.error, IndexError, KeyError):
        pass
    if not t.title:
        t.title = os.path.splitext(os.path.basename(path))[0]
    return t


# ---- the card ------------------------------------------------------------

def walk_card(root):
    """Audio files by folder, in name order; hidden folders and .trash skipped."""
    out = collections.OrderedDict()
    for d, dirs, files in os.walk(root):
        dirs[:] = sorted(x for x in dirs if not x.startswith("."))
        music = sorted(f for f in files if f.lower().endswith(AUDIO_EXT) and not f.startswith("._"))
        if music:
            out[d] = [os.path.join(d, f) for f in music]
    return out


def lrc_path(audio):
    return os.path.splitext(audio)[0] + ".lrc"


def has_lrc(audio):
    stem = os.path.splitext(audio)[0]
    return os.path.exists(stem + ".lrc") or os.path.exists(stem + ".LRC")


def folder_cover(d):
    try:
        names = os.listdir(d)
    except OSError:
        return None
    for n in sorted(names):
        base, ext = os.path.splitext(n)
        if ext.lower() in COVER_EXT and base.lower() in COVER_NAMES:
            return os.path.join(d, n)
    return None


def write_file(path, data):
    """Write through a hidden temporary file, so a pulled card never holds
    half a file under the real name."""
    d, name = os.path.split(path)
    tmp = os.path.join(d, ".%s.v1fetch-tmp" % name)
    try:
        with open(tmp, "wb") as f:
            f.write(data)
        os.replace(tmp, path)
    except OSError:
        try:
            os.remove(tmp)
        except OSError:
            pass
        raise


# ---- network -------------------------------------------------------------

class Http(object):
    def __init__(self, user_agent=USER_AGENT, timeout=20, tries=4, backoff=2.0, mb_gap=1.1):
        self.ua = user_agent
        self.timeout = timeout
        self.tries = tries
        self.backoff = backoff
        self.mb_gap = mb_gap
        self._mb_last = 0.0
        self.errors = 0

    def get(self, url, kind="json", limited=False):
        """Body (bytes), or None for 404. Retries 429, 503 and network
        errors. kind="json" returns the parsed object."""
        for attempt in range(self.tries):
            if limited:
                wait = self._mb_last + self.mb_gap - time.time()
                if wait > 0:
                    time.sleep(wait)
                self._mb_last = time.time()
            req = urllib.request.Request(url, headers={
                "User-Agent": self.ua,
                "Accept": "application/json" if kind == "json" else "image/*"})
            try:
                with urllib.request.urlopen(req, timeout=self.timeout) as r:
                    body = r.read()
                return json.loads(body.decode("utf-8")) if kind == "json" else body
            except urllib.error.HTTPError as e:
                if e.code in (400, 404):
                    return None
                if e.code not in (429, 500, 502, 503, 504):
                    self.errors += 1
                    return None
            except (urllib.error.URLError, OSError, ValueError):
                pass
            if attempt + 1 < self.tries:
                time.sleep(self.backoff * (2 ** attempt))
        self.errors += 1
        return None


def q(params):
    return urllib.parse.urlencode([(k, v) for k, v in params if v not in (None, "")])


# ---- lyrics --------------------------------------------------------------

def pick_lyrics(rec, synced_only):
    """(kind, text) from an LRCLIB record: kind is synced, plain,
    instrumental or None."""
    if not rec:
        return None, None
    if rec.get("instrumental"):
        return "instrumental", None
    s = (rec.get("syncedLyrics") or "").strip()
    if s:
        return "synced", s
    p = (rec.get("plainLyrics") or "").strip()
    if p and not synced_only:
        return "plain", p
    return None, None


def find_lyrics(http, base, t, synced_only=False):
    dur = int(round(t.duration)) if t.duration >= 1 else None
    artist = t.artist or t.albumartist
    if not artist:
        return None, None
    tries = [(t.album, dur)]
    if t.album:
        tries.append(("", dur))
    for album, d in tries:
        rec = http.get("%s/api/get?%s" % (base, q([
            ("track_name", t.title), ("artist_name", artist),
            ("album_name", album), ("duration", d)])))
        kind, text = pick_lyrics(rec, synced_only)
        if kind:
            return kind, text
    found = http.get("%s/api/search?%s" % (base, q([
        ("track_name", t.title), ("artist_name", artist)])))
    best = (None, None)
    for rec in found if isinstance(found, list) else []:
        rd = rec.get("duration")
        if dur and isinstance(rd, (int, float)) and abs(rd - t.duration) > 2:
            continue
        kind, text = pick_lyrics(rec, synced_only)
        if kind == "synced":
            return kind, text
        if kind and not best[0]:
            best = (kind, text)
    return best


def lrc_text(text):
    lines = text.replace("\r\n", "\n").replace("\r", "\n").split("\n")
    return ("\n".join(l.rstrip() for l in lines).strip("\n") + "\n").encode("utf-8")


# ---- covers --------------------------------------------------------------

LUCENE_SPECIAL = re.compile(r'([+\-&|!(){}\[\]^"~*?:\\/])')


def lucene(s):
    return '"%s"' % LUCENE_SPECIAL.sub(r"\\\1", s)


def album_of(tracks):
    """The folder's main album: (album, album artist), most tracks win."""
    c = collections.Counter((t.album, t.albumartist or t.artist) for t in tracks if t.album)
    if not c:
        return None, None
    (album, artist), _ = c.most_common(1)[0]
    return album, artist


def tagged_release(tracks):
    """(release id, release group id) from MusicBrainz tags, or None."""
    for t in tracks:
        if t.mb_album or t.mb_group:
            return t.mb_album, t.mb_group
    return None


def searched_releases(http, base, tracks, min_score):
    """(release id, release group id) pairs from a MusicBrainz search,
    best first: the folder's track count, then the score."""
    album, artist = album_of(tracks)
    if not album:
        return []
    query = "release:%s" % lucene(album)
    if artist:
        query += " AND artist:%s" % lucene(artist)
    res = http.get("%s/ws/2/release/?%s" % (base, q([
        ("query", query), ("fmt", "json"), ("limit", "10")])), limited=True)
    rels = (res or {}).get("releases") or []
    n = len(tracks)
    good = [r for r in rels if int(r.get("score", 0)) >= min_score and r.get("id")]
    good.sort(key=lambda r: (r.get("track-count") != n, -int(r.get("score", 0))))   # stable
    return [(r["id"], (r.get("release-group") or {}).get("id", "")) for r in good[:3]]


def image_kind(data):
    if data[:3] == b"\xff\xd8\xff":
        return "jpg"
    if data[:8] == b"\x89PNG\r\n\x1a\n":
        return "png"
    return None


def jpeg_progressive(data):
    """True for a progressive JPEG (SOF2/SOF6/SOF10/SOF14)."""
    i = 2
    while i + 4 <= len(data):
        if data[i] != 0xFF:
            return False
        m = data[i + 1]
        if m == 0xFF:
            i += 1
            continue
        if m in (0xD8, 0x01) or 0xD0 <= m <= 0xD7:
            i += 2
            continue
        if m in (0xC2, 0xC6, 0xCA, 0xCE):
            return True
        if m in (0xC0, 0xC1, 0xC3, 0xC5, 0xC7, 0xC9, 0xCB, 0xCD, 0xDA):
            return False
        i += 2 + struct.unpack(">H", data[i + 2:i + 4])[0]
    return False


def find_cover(http, mb_base, caa_base, tracks, size, min_score):
    """Image bytes: the tagged release first; a search only if that has no
    front cover."""
    tried = set()

    def fetch(pairs):
        for rid, gid in pairs:
            urls = []
            if rid:
                urls.append("%s/release/%s/front-%d" % (caa_base, rid, size))
            if gid:
                urls.append("%s/release-group/%s/front-%d" % (caa_base, gid, size))
            for u in urls:
                if u in tried:
                    continue
                tried.add(u)
                data = http.get(u, kind="image")
                if data and image_kind(data):
                    return data
        return None

    tag = tagged_release(tracks)
    data = fetch([tag]) if tag else None
    return data or fetch(searched_releases(http, mb_base, tracks, min_score))


# ---- run -----------------------------------------------------------------

def run(args, out=sys.stdout):
    root = os.path.abspath(args.card)
    if not os.path.isdir(root):
        print("v1fetch: not a folder: %s" % args.card, file=sys.stderr)
        return 2
    http = Http(user_agent=args.user_agent, mb_gap=args.mb_gap, backoff=args.backoff)
    stats = collections.Counter()
    folders = walk_card(root)

    def say(msg):
        if args.verbose:
            print(msg, file=out)

    write_errors = []

    def save(path, data):
        try:
            write_file(path, data)
            return True
        except OSError as e:
            write_errors.append(path)
            print("could not write %s: %s" % (os.path.relpath(path, root), e.strerror or e), file=out)
            return False

    for d, files in folders.items():
        tracks = [read_track(p) for p in files]
        rel = os.path.relpath(d, root)

        if args.lyrics:
            for t in tracks:
                name = os.path.relpath(t.path, root)
                if has_lrc(t.path) and not args.force:
                    stats["lyrics_have_lrc"] += 1
                    continue
                if t.lyrics and not args.force:
                    stats["lyrics_in_tags"] += 1
                    continue
                kind, text = find_lyrics(http, args.lrclib, t, args.synced_only)
                if kind == "instrumental":
                    stats["lyrics_instrumental"] += 1
                    say("lyrics  instrumental  %s" % name)
                elif kind:
                    if not args.dry_run and not save(lrc_path(t.path), lrc_text(text)):
                        continue
                    stats["lyrics_" + kind] += 1
                    say("lyrics  %-12s  %s" % (kind, name))
                else:
                    stats["lyrics_not_found"] += 1
                    say("lyrics  not found     %s" % name)

        if args.covers:
            have = folder_cover(d)
            ours = have and os.path.basename(have).lower() in ("cover.jpg", "cover.png")
            if have and not (args.force and ours):
                stats["covers_have"] += 1
            elif not any(t.album for t in tracks) and not any(t.mb_album or t.mb_group for t in tracks):
                stats["covers_no_album_tag"] += 1
                say("cover   no album tag  %s" % rel)
            else:
                data = find_cover(http, args.musicbrainz, args.coverart, tracks, args.size, args.min_score)
                if data:
                    kind = image_kind(data)
                    if not args.dry_run:
                        new = os.path.join(d, "cover." + kind)
                        if not save(new, data):      # the old cover stays until the new one is written
                            continue
                        if have and have != new:
                            try:
                                os.remove(have)
                            except OSError:
                                pass
                    stats["covers_saved"] += 1
                    if kind == "jpg" and jpeg_progressive(data):
                        stats["covers_progressive"] += 1
                    say("cover   saved %-6s  %s" % (kind, rel))
                else:
                    stats["covers_not_found"] += 1
                    say("cover   not found     %s" % rel)

    lines = []
    if args.lyrics:
        lines.append("lyrics: %d synced, %d plain, %d instrumental, %d not found; "
                     "skipped %d with .lrc, %d with lyrics in the file" % (
                         stats["lyrics_synced"], stats["lyrics_plain"], stats["lyrics_instrumental"],
                         stats["lyrics_not_found"], stats["lyrics_have_lrc"], stats["lyrics_in_tags"]))
    if args.covers:
        lines.append("covers: %d saved (%d progressive JPEG), %d not found, %d without album tag; "
                     "skipped %d with a cover file" % (
                         stats["covers_saved"], stats["covers_progressive"], stats["covers_not_found"],
                         stats["covers_no_album_tag"], stats["covers_have"]))
    if http.errors:
        lines.append("network: %d requests failed after retries" % http.errors)
    if write_errors:
        lines.append("card: %d files could not be written (is the card read-only or full?)" % len(write_errors))
    if args.dry_run:
        lines.append("dry run: nothing was written")
    for l in lines:
        print(l, file=out)
    return 1 if write_errors else 0


def parse_args(argv):
    p = argparse.ArgumentParser(
        prog="v1fetch",
        description="Fetch lyrics (LRCLIB) and album covers (Cover Art Archive) "
                    "for the music on a mounted V1 card. Audio files are not changed.")
    p.add_argument("card", help="the card's folder, e.g. /Volumes/V1 or E:\\")
    p.add_argument("--no-lyrics", dest="lyrics", action="store_false", help="covers only")
    p.add_argument("--no-covers", dest="covers", action="store_false", help="lyrics only")
    p.add_argument("--synced-only", action="store_true", help="skip lyrics without timestamps")
    p.add_argument("--size", type=int, choices=(250, 500, 1200), default=500,
                   help="cover size in pixels (default 500)")
    p.add_argument("--force", action="store_true",
                   help="fetch again over our own .lrc and cover files, and for files "
                        "with lyrics in their tags; other cover files are kept")
    p.add_argument("--dry-run", action="store_true", help="look up, write nothing")
    p.add_argument("--min-score", type=int, default=90,
                   help="lowest MusicBrainz search score to accept (default 90)")
    p.add_argument("-v", "--verbose", action="store_true", help="a line per track and folder")
    p.add_argument("--user-agent", default=USER_AGENT, help=argparse.SUPPRESS)
    p.add_argument("--lrclib", default=os.environ.get("V1FETCH_LRCLIB", LRCLIB), help=argparse.SUPPRESS)
    p.add_argument("--musicbrainz", default=os.environ.get("V1FETCH_MUSICBRAINZ", MUSICBRAINZ),
                   help=argparse.SUPPRESS)
    p.add_argument("--coverart", default=os.environ.get("V1FETCH_COVERART", COVERART), help=argparse.SUPPRESS)
    p.add_argument("--mb-gap", type=float, default=1.1, help=argparse.SUPPRESS)
    p.add_argument("--backoff", type=float, default=2.0, help=argparse.SUPPRESS)
    a = p.parse_args(argv)
    if not a.lyrics and not a.covers:
        p.error("--no-lyrics and --no-covers leave nothing to do")
    return a


if __name__ == "__main__":
    sys.exit(run(parse_args(sys.argv[1:])))
