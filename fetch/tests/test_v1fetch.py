"""Offline tests for v1fetch: tag readers on hand-made files, and the whole
run against a fake LRCLIB / MusicBrainz / Cover Art Archive server."""

import http.server
import io
import json
import os
import shutil
import struct
import sys
import tempfile
import threading
import unittest
import urllib.parse

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import v1fetch  # noqa: E402

JPEG = b"\xff\xd8\xff\xe0\x00\x10JFIF\x00\x01\x01\x00\x00\x01\x00\x01\x00\x00" \
       b"\xff\xc0\x00\x11\x08\x00\x10\x00\x10\x03\x01\x22\x00\x02\x11\x01\x03\x11\x01" \
       b"\xff\xd9"
JPEG_PROG = JPEG.replace(b"\xff\xc0", b"\xff\xc2")
PNG = b"\x89PNG\r\n\x1a\n" + b"\x00" * 16


# ---- fixtures ------------------------------------------------------------

def flac_bytes(comments, seconds=200.0, rate=44100, picture=False):
    total = int(seconds * rate)
    si = bytearray(34)
    si[10] = (rate >> 12) & 0xFF
    si[11] = (rate >> 4) & 0xFF
    si[12] = ((rate & 0x0F) << 4) | (1 << 1) | 0   # 2 channels, 16 bit (bits only)
    si[13] = 0xF0 | ((total >> 32) & 0x0F)
    si[14:18] = struct.pack(">I", total & 0xFFFFFFFF)
    vendor = b"test"
    vc = struct.pack("<I", len(vendor)) + vendor + struct.pack("<I", len(comments))
    for c in comments:
        b = c.encode("utf-8")
        vc += struct.pack("<I", len(b)) + b
    blocks = [(0, bytes(si)), (4, vc)]
    if picture:
        blocks.append((6, b"\x00" * 32))
    out = b"fLaC"
    for i, (kind, body) in enumerate(blocks):
        last = 0x80 if i == len(blocks) - 1 else 0
        out += bytes([last | kind]) + struct.pack(">I", len(body))[1:] + body
    return out + b"\xff\xf8" + b"\x00" * 64


def id3_text(fid, text, ver=3, enc=3):
    if enc == 1:
        data = bytes([1]) + "﻿".encode("utf-16-le") + text.encode("utf-16-le") if False else \
            bytes([1]) + text.encode("utf-16")
    else:
        data = bytes([enc]) + text.encode("utf-8" if enc == 3 else "latin-1")
    return id3_frame(fid, data, ver)


def id3_frame(fid, data, ver=3):
    if ver == 4:
        n = len(data)
        size = bytes([(n >> 21) & 0x7F, (n >> 14) & 0x7F, (n >> 7) & 0x7F, n & 0x7F])
    else:
        size = struct.pack(">I", len(data))
    return fid.encode("latin-1") + size + b"\x00\x00" + data


def mp3_bytes(frames, ver=3, xing_frames=None, cbr_frames=0):
    body = b"".join(frames)
    n = len(body)
    head = b"ID3" + bytes([ver, 0, 0]) + bytes(
        [(n >> 21) & 0x7F, (n >> 14) & 0x7F, (n >> 7) & 0x7F, n & 0x7F])
    hdr = b"\xff\xfb\x90\x00"            # MPEG1 layer III, 128 kbit/s, 44.1 kHz, stereo
    frame_len = 417
    audio = b""
    if xing_frames is not None:
        x = hdr + b"\x00" * 32 + b"Xing" + struct.pack(">II", 1, xing_frames)
        audio += x + b"\x00" * (frame_len - len(x))
    for _ in range(cbr_frames):
        audio += hdr + b"\x00" * (frame_len - 4)
    return head + body + audio


class FakeServer(object):
    """LRCLIB, MusicBrainz and the Cover Art Archive on one local port."""

    def __init__(self):
        self.lyrics = {}       # (track, artist, album or "", duration or None) -> record
        self.search = {}       # (track, artist) -> list
        self.releases = {}     # query -> list
        self.images = {}       # path -> bytes
        self.fail_once = set() # paths that answer 503 the first time
        self.log = []
        srv = self

        class H(http.server.BaseHTTPRequestHandler):
            def log_message(self, *a):
                pass

            def do_GET(self):
                u = urllib.parse.urlparse(self.path)
                qs = dict(urllib.parse.parse_qsl(u.query))
                srv.log.append((u.path, qs, self.headers.get("User-Agent")))
                if u.path in srv.fail_once:
                    srv.fail_once.discard(u.path)
                    return self.send(503, b"busy")
                if u.path == "/api/get":
                    d = qs.get("duration")
                    rec = srv.lyrics.get((qs.get("track_name"), qs.get("artist_name"),
                                          qs.get("album_name", ""), int(d) if d else None))
                    if rec is None:
                        return self.send(404, json.dumps({"name": "TrackNotFound"}).encode())
                    return self.send(200, json.dumps(rec).encode())
                if u.path == "/api/search":
                    return self.send(200, json.dumps(
                        srv.search.get((qs.get("track_name"), qs.get("artist_name")), [])).encode())
                if u.path == "/ws/2/release/":
                    rels = srv.releases.get(qs.get("query"), [])
                    return self.send(200, json.dumps({"count": len(rels), "releases": rels}).encode())
                if u.path in srv.images:
                    self.send_response(307)
                    self.send_header("Location", "/img" + u.path)
                    self.end_headers()
                    return
                if u.path.startswith("/img/") and u.path[4:] in srv.images:
                    return self.send(200, srv.images[u.path[4:]], "image/jpeg")
                return self.send(404, b"not found")

            def send(self, code, body, ctype="application/json"):
                self.send_response(code)
                self.send_header("Content-Type", ctype)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

        self.httpd = http.server.HTTPServer(("127.0.0.1", 0), H)
        self.base = "http://127.0.0.1:%d" % self.httpd.server_address[1]
        threading.Thread(target=self.httpd.serve_forever, daemon=True).start()

    def close(self):
        self.httpd.shutdown()
        self.httpd.server_close()


# ---- tags ----------------------------------------------------------------

class TagTests(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()

    def tearDown(self):
        shutil.rmtree(self.dir)

    def put(self, name, data):
        p = os.path.join(self.dir, name)
        with open(p, "wb") as f:
            f.write(data)
        return p

    def test_flac(self):
        p = self.put("a.flac", flac_bytes([
            "TITLE=Nơi này có anh", "artist=Sơn Tùng M-TP", "ALBUM=m-tp M-TP",
            "ALBUM ARTIST=Sơn Tùng M-TP", "MUSICBRAINZ_ALBUMID=rel-1",
            "MUSICBRAINZ_RELEASEGROUPID=grp-1", "UNSYNCEDLYRICS=la la"], seconds=261.5, picture=True))
        t = v1fetch.read_track(p)
        self.assertEqual(t.title, "Nơi này có anh")
        self.assertEqual(t.artist, "Sơn Tùng M-TP")
        self.assertEqual(t.albumartist, "Sơn Tùng M-TP")
        self.assertEqual((t.mb_album, t.mb_group), ("rel-1", "grp-1"))
        self.assertAlmostEqual(t.duration, 261.5, places=2)
        self.assertTrue(t.lyrics and t.picture)

    def test_mp3_v23_xing(self):
        p = self.put("b.mp3", mp3_bytes([
            id3_text("TIT2", "Song"), id3_text("TPE1", "Artist", enc=1),
            id3_text("TALB", "Album", enc=0), id3_text("TPE2", "Band"),
            id3_frame("TXXX", b"\x03MusicBrainz Album Id\x00rel-9"),
            id3_frame("APIC", b"\x00image/jpeg\x00\x03\x00" + JPEG)], xing_frames=7656))
        t = v1fetch.read_track(p)
        self.assertEqual((t.title, t.artist, t.album, t.albumartist), ("Song", "Artist", "Album", "Band"))
        self.assertEqual(t.mb_album, "rel-9")
        self.assertTrue(t.picture)
        self.assertAlmostEqual(t.duration, 7656 * 1152 / 44100.0, places=2)

    def test_mp3_v24_lyrics_and_cbr(self):
        uslt = b"\x03eng\x00Line one\nLine two"
        p = self.put("c.mp3", mp3_bytes([
            id3_text("TIT2", "Four", ver=4), id3_text("TPE1", "Band\x00Guest", ver=4),
            id3_frame("USLT", uslt, ver=4)], ver=4, cbr_frames=100))
        t = v1fetch.read_track(p)
        self.assertEqual(t.title, "Four")
        self.assertEqual(t.artist, "Band")          # the first of a v2.4 list
        self.assertTrue(t.lyrics)
        self.assertAlmostEqual(t.duration, 100 * 417 * 8 / 128000.0, places=2)

    def test_mp3_txxx_lyrics_like_ffmpeg(self):
        p = self.put("d.mp3", mp3_bytes([
            id3_text("TIT2", "X"), id3_frame("TXXX", b"\x03USLT\x00words")], cbr_frames=4))
        self.assertTrue(v1fetch.read_track(p).lyrics)

    def test_id3v1_and_file_name(self):
        v1 = b"TAG" + b"Old Title".ljust(30, b"\x00") + b"Old Artist".ljust(30, b"\x00") + \
            b"Old Album".ljust(30, b"\x00") + b"\x00" * 35
        p = self.put("e.mp3", b"\xff\xfb\x90\x00" + b"\x00" * 413 + v1)
        t = v1fetch.read_track(p)
        self.assertEqual((t.title, t.artist, t.album), ("Old Title", "Old Artist", "Old Album"))
        p2 = self.put("Untagged Song.mp3", b"\x00" * 10)
        self.assertEqual(v1fetch.read_track(p2).title, "Untagged Song")

    def test_broken_files_do_not_raise(self):
        for name, data in (("x.flac", b"fLaC\x84\x00\x00\x40"), ("y.mp3", b"ID3\x03\x00\x00\x7f\x7f\x7f\x7f"),
                           ("z.flac", b"")):
            t = v1fetch.read_track(self.put(name, data))
            self.assertEqual(t.title, os.path.splitext(name)[0])

    def test_lucene_and_jpeg(self):
        self.assertEqual(v1fetch.lucene('AC/DC "Live"'), '"AC\\/DC \\"Live\\""')
        self.assertEqual(v1fetch.image_kind(JPEG), "jpg")
        self.assertEqual(v1fetch.image_kind(PNG), "png")
        self.assertIsNone(v1fetch.image_kind(b"<html>"))
        self.assertFalse(v1fetch.jpeg_progressive(JPEG))
        self.assertTrue(v1fetch.jpeg_progressive(JPEG_PROG))


# ---- whole runs ----------------------------------------------------------

class RunTests(unittest.TestCase):
    def setUp(self):
        self.srv = FakeServer()
        self.card = tempfile.mkdtemp()
        os.makedirs(os.path.join(self.card, "Album One"))
        os.makedirs(os.path.join(self.card, "Duets"))
        os.makedirs(os.path.join(self.card, ".trash", "Gone"))
        self.put("Album One/01 Sine.flac", flac_bytes([
            "TITLE=A Sine Tone", "ARTIST=Test Band", "ALBUM=Album One"], seconds=5.2))
        self.put("Album One/02 Tone.mp3", mp3_bytes([
            id3_text("TIT2", "Tone E660"), id3_text("TPE1", "Test Band"),
            id3_text("TALB", "Album One")], xing_frames=172))          # 4.49 s
        self.put("Duets/Duet.flac", flac_bytes([
            "TITLE=Duet", "ARTIST=Test Band & Guest", "ALBUM=Duets", "ALBUMARTIST=Test Band"], seconds=120))
        self.put("Duets/A Second.flac", flac_bytes([
            "TITLE=Second Song", "ARTIST=Test Band", "ALBUM=Duets", "ALBUMARTIST=Test Band",
            "LYRICS=already here"], seconds=90))
        self.put(".trash/Gone/x.flac", flac_bytes(["TITLE=Gone", "ARTIST=Nobody", "ALBUM=Gone"]))

    def tearDown(self):
        self.srv.close()
        shutil.rmtree(self.card)

    def put(self, rel, data):
        p = os.path.join(self.card, rel)
        with open(p, "wb") as f:
            f.write(data)
        return p

    def read(self, rel, mode="r"):
        with open(os.path.join(self.card, rel), mode) as f:
            return f.read()

    def exists(self, rel):
        return os.path.exists(os.path.join(self.card, rel))

    def go(self, *extra):
        argv = [self.card, "--lrclib", self.srv.base, "--musicbrainz", self.srv.base,
                "--coverart", self.srv.base, "--mb-gap", "0", "--backoff", "0", "-v"] + list(extra)
        out = io.StringIO()
        rc = v1fetch.run(v1fetch.parse_args(argv), out)
        return rc, out.getvalue()

    def q(self, album, artist):
        return "release:%s AND artist:%s" % (v1fetch.lucene(album), v1fetch.lucene(artist))

    def test_lyrics_synced_plain_and_skips(self):
        s = self.srv
        s.lyrics[("A Sine Tone", "Test Band", "Album One", 5)] = {
            "instrumental": False, "syncedLyrics": "[00:00.00] First\r\n[00:01.50] Second",
            "plainLyrics": "First\nSecond"}
        # Album-less match only, plain lyrics only.
        s.lyrics[("Duet", "Test Band & Guest", "", 120)] = {
            "instrumental": False, "syncedLyrics": None, "plainLyrics": "We sing\n\nTogether"}
        rc, out = self.go("--no-covers")
        self.assertEqual(rc, 0)
        self.assertEqual(self.read("Album One/01 Sine.lrc"), "[00:00.00] First\n[00:01.50] Second\n")
        self.assertEqual(self.read("Duets/Duet.lrc"), "We sing\n\nTogether\n")
        self.assertFalse(self.exists("Album One/02 Tone.lrc"))      # not found
        self.assertFalse(self.exists("Duets/A Second.lrc"))         # lyrics in its tags
        self.assertFalse(self.exists(".trash/Gone/x.lrc"))
        self.assertIn("lyrics: 1 synced, 1 plain, 0 instrumental, 1 not found; "
                      "skipped 0 with .lrc, 1 with lyrics in the file", out)
        ua = {x[2] for x in s.log}
        self.assertEqual(ua, {v1fetch.USER_AGENT})
        self.assertFalse(any(n.startswith(".") for n in os.listdir(os.path.join(self.card, "Duets"))))
        # A second run finds the .lrc files and asks for nothing new about them.
        n = len(s.log)
        rc, out = self.go("--no-covers")
        self.assertIn("skipped 2 with .lrc, 1 with lyrics in the file", out)
        self.assertFalse(any(q.get("track_name") in ("A Sine Tone", "Duet") for _, q, _ in s.log[n:]))

    def test_lyrics_search_by_duration_and_instrumental(self):
        s = self.srv
        s.search[("Tone E660", "Test Band")] = [
            {"duration": 200, "syncedLyrics": "[00:01.00] wrong length", "plainLyrics": "x"},
            {"duration": 5, "syncedLyrics": None, "plainLyrics": "plain one"},
            {"duration": 4, "syncedLyrics": "[00:00.50] right", "plainLyrics": "right"},
        ]
        s.lyrics[("A Sine Tone", "Test Band", "Album One", 5)] = {"instrumental": True}
        rc, out = self.go("--no-covers")
        self.assertEqual(self.read("Album One/02 Tone.lrc"), "[00:00.50] right\n")
        self.assertFalse(self.exists("Album One/01 Sine.lrc"))
        self.assertIn("1 synced, 0 plain, 1 instrumental", out)

    def test_synced_only_force_and_dry_run(self):
        s = self.srv
        s.lyrics[("Duet", "Test Band & Guest", "Duets", 120)] = {"plainLyrics": "plain"}
        s.lyrics[("Second Song", "Test Band", "Duets", 90)] = {"syncedLyrics": "[00:02.00] now synced"}
        self.put("Album One/01 Sine.LRC", b"[00:00.00] mine\n")
        rc, out = self.go("--no-covers", "--synced-only", "--force", "--dry-run")
        self.assertIn("dry run: nothing was written", out)
        self.assertFalse(self.exists("Duets/A Second.lrc"))
        rc, out = self.go("--no-covers", "--synced-only", "--force")
        self.assertFalse(self.exists("Duets/Duet.lrc"))             # plain only: skipped
        self.assertEqual(self.read("Duets/A Second.lrc"), "[00:02.00] now synced\n")

    def test_cover_by_search_prefers_track_count(self):
        s = self.srv
        s.releases[self.q("Duets", "Test Band")] = [
            {"id": "r-big", "score": 100, "track-count": 14, "release-group": {"id": "g-1"}},
            {"id": "r-two", "score": 95, "track-count": 2, "release-group": {"id": "g-1"}},
            {"id": "r-low", "score": 40, "track-count": 2},
        ]
        s.images["/release/r-two/front-500"] = JPEG
        s.images["/release/r-big/front-500"] = PNG
        s.releases[self.q("Album One", "Test Band")] = [
            {"id": "r-a1", "score": 98, "track-count": 2, "release-group": {"id": "g-a1"}}]
        s.images["/release-group/g-a1/front-500"] = JPEG_PROG       # release has none: its group
        rc, out = self.go("--no-lyrics")
        self.assertEqual(self.read("Duets/cover.jpg", "rb"), JPEG)
        self.assertEqual(self.read("Album One/cover.jpg", "rb"), JPEG_PROG)
        self.assertIn("covers: 2 saved (1 progressive JPEG), 0 not found", out)
        paths = [p for p, _, _ in s.log]
        self.assertNotIn("/release/r-low/front-500", paths)
        self.assertIn("/release/r-two/front-500", paths)
        self.assertNotIn("/release/r-big/front-500", paths)

    def test_cover_from_tags_size_skip_and_not_found(self):
        s = self.srv
        self.put("Duets/Duet.flac", flac_bytes([
            "TITLE=Duet", "ARTIST=Test Band", "ALBUM=Duets", "MUSICBRAINZ_ALBUMID=tagged-id"]))
        s.images["/release/tagged-id/front-250"] = JPEG
        self.put("Album One/Folder.JPG", JPEG)
        rc, out = self.go("--no-lyrics", "--size", "250")
        self.assertEqual(self.read("Duets/cover.jpg", "rb"), JPEG)
        self.assertNotIn("/ws/2/release/", [p for p, _, _ in s.log])   # no search with a tag
        self.assertIn("skipped 1 with a cover file", out)
        self.assertEqual(self.read("Album One/Folder.JPG", "rb"), JPEG)
        os.makedirs(os.path.join(self.card, "Loose"))
        self.put("Loose/song.flac", flac_bytes(["TITLE=Alone", "ARTIST=Someone"]))
        self.put("Loose/other.flac", flac_bytes(["TITLE=Odd", "ARTIST=Someone", "ALBUM=Nowhere"]))
        rc, out = self.go("--no-lyrics", "--size", "250")
        self.assertIn("1 not found", out)
        self.assertFalse(self.exists("Loose/cover.jpg"))

    def test_cover_force_replaces_only_ours_and_rejects_html(self):
        s = self.srv
        s.releases[self.q("Duets", "Test Band")] = [{"id": "r-two", "score": 100, "track-count": 2}]
        s.images["/release/r-two/front-500"] = PNG
        self.put("Duets/cover.jpg", JPEG)
        rc, out = self.go("--no-lyrics", "--force")
        self.assertEqual(self.read("Duets/cover.png", "rb"), PNG)
        self.assertFalse(self.exists("Duets/cover.jpg"))
        s.releases[self.q("Album One", "Test Band")] = [{"id": "r-h", "score": 100}]
        s.images["/release/r-h/front-500"] = b"<html>error</html>"
        rc, out = self.go("--no-lyrics")
        self.assertFalse(self.exists("Album One/cover.jpg"))
        self.assertIn("1 not found", out)

    def test_read_only_card_keeps_going_and_keeps_old_cover(self):
        s = self.srv
        s.lyrics[("A Sine Tone", "Test Band", "Album One", 5)] = {"syncedLyrics": "[00:00.00] ok"}
        s.releases[self.q("Duets", "Test Band")] = [{"id": "r-two", "score": 100, "track-count": 2}]
        s.images["/release/r-two/front-500"] = PNG
        self.put("Duets/cover.jpg", JPEG)
        real = v1fetch.write_file

        def ro(path, data):
            raise OSError(30, "Read-only file system", path)
        v1fetch.write_file = ro
        try:
            rc, out = self.go("--force")
        finally:
            v1fetch.write_file = real
        self.assertEqual(rc, 1)
        self.assertIn("could not write", out)
        self.assertIn("Read-only file system", out)
        self.assertEqual(self.read("Duets/cover.jpg", "rb"), JPEG)
        self.assertFalse(self.exists("Duets/cover.png"))

    def test_write_file_leaves_no_temp_on_error(self):
        d = os.path.join(self.card, "Album One")
        target = os.path.join(d, "x.lrc")
        os.makedirs(target)                     # a folder where the file should go: replace fails
        with self.assertRaises(OSError):
            v1fetch.write_file(target, b"data")
        self.assertEqual([n for n in os.listdir(d) if "v1fetch-tmp" in n], [])

    def test_retry_after_503(self):
        s = self.srv
        s.fail_once.add("/api/get")
        s.lyrics[("A Sine Tone", "Test Band", "Album One", 5)] = {"syncedLyrics": "[00:00.00] ok"}
        rc, out = self.go("--no-covers")
        self.assertEqual(self.read("Album One/01 Sine.lrc"), "[00:00.00] ok\n")
        self.assertNotIn("network:", out)

    def test_network_down(self):
        self.srv.close()
        argv = [self.card, "--lrclib", "http://127.0.0.1:9", "--musicbrainz", "http://127.0.0.1:9",
                "--coverart", "http://127.0.0.1:9", "--mb-gap", "0", "--backoff", "0"]
        out = io.StringIO()
        self.assertEqual(v1fetch.run(v1fetch.parse_args(argv), out), 0)
        self.assertIn("requests failed after retries", out.getvalue())
        self.srv = FakeServer()           # for tearDown

    def test_not_a_folder(self):
        args = v1fetch.parse_args([os.path.join(self.card, "nope")])
        self.assertEqual(v1fetch.run(args, io.StringIO()), 2)


if __name__ == "__main__":
    unittest.main()
