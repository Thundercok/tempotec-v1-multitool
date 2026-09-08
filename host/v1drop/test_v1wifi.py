#!/usr/bin/python3
"""Tests for v1wifi.py and firmware/sync/v1-sync together: the real server on
this Mac, the real script in BusyBox ash (a container), in a fake root.

Run: python3 host/v1drop/test_v1wifi.py        (needs Docker with alpine)
No device, no ~/Music, no real v1drop records.
"""
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import unittest
import urllib.error
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True
sys.path.insert(0, HERE)
import v1drop  # noqa: E402
import v1wifi  # noqa: E402

SCRIPT = os.path.join(HERE, "../../firmware/sync/v1-sync")
KEY = "00ff" + "5c36" * 15              # with bytes that turn into NUL in the HMAC pads
CARD = "/usr/data/mnt/sd_0"
SETUP = r'''
rm -rf /r /shim; mkdir -p /r/tmp /r/run /r/dev /r/proc /r/usr/data/player/bin /r/usr/data/mnt/sd_0 \
  /r/sys/class/power_supply/ac /r/sys/class/power_supply/usb /shim
ln -s /dev/urandom /r/dev/urandom
echo "/dev/x /r/usr/data/mnt/sd_0 exfat rw,relatime 0 0" > /r/proc/mounts
echo "10.00 1.0" > /r/proc/uptime
echo 1 > /r/sys/class/power_supply/ac/online; echo 0 > /r/sys/class/power_supply/usb/online
cat > /shim/ifconfig <<'X'
#!/bin/sh
echo "ifconfig $*" >> /r/calls
[ "$2" = 0.0.0.0 ] && rm -f /r/addr
case "$2" in [1-9]*) echo "$2" > /r/addr;; esac
[ -n "$2" ] || { [ -e /r/addr ] && echo "  inet addr:$(cat /r/addr)"; }
exit 0
X
cat > /shim/udhcpc <<'X'
#!/bin/sh
echo "udhcpc" >> /r/calls
while [ "$1" != -s ]; do shift; done
interface=wlan0 ip=10.0.0.9 subnet=255.255.255.0 router=10.0.0.1 "$2" bound
X
cat > /shim/wpa_cli <<'X'
#!/bin/sh
echo "wpa_state=$(cat /r/wpa 2>/dev/null || echo COMPLETED)"
X
cat > /shim/df <<'X'
#!/bin/sh
echo "Filesystem 1K-blocks Used Available Use% Mounted on"
echo "/dev/x 9 9 $(cat /r/free 2>/dev/null || echo 90000000) 1% $2"
X
cat > /r/usr/data/player/bin/player <<'X'
#!/bin/sh
echo "$*" >> /r/player
[ ! -e /r/old_player ] || { echo "err unknown command"; exit 2; }
X
chmod +x /shim/* /r/usr/data/player/bin/player
'''


def docker(*args, **kw):
    return subprocess.run(["docker"] + list(args), stdin=kw.pop("stdin", subprocess.DEVNULL),
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=100, **kw)


class Handler(v1wifi.Handler):
    """Can cut a file short, damage it, or send it slowly."""
    def send_file(self, e):
        srv = self.server
        srv.ranges.append(self.headers.get("Range"))
        real = self.wfile
        if srv.trouble:
            what, amount = srv.trouble.pop(0)
            test = self

            class Bad:
                sent = 0

                def write(self, data):
                    if len(data) < 1000 or what == "none":      # the headers
                        return real.write(data)
                    if what == "cut":
                        data = data[:max(0, amount - Bad.sent)]
                        Bad.sent += len(data)
                        real.write(data)
                        if Bad.sent >= amount:
                            raise OSError("cut")
                    elif what == "damage":
                        real.write(b"\xff" + data[1:])
                    elif what == "slow":
                        real.write(data)
                        threading.Event().wait(amount)

                def flush(self):
                    real.flush()
            test.wfile = Bad()
        try:
            super().send_file(e)
        finally:
            cut = self.wfile is not real
            self.wfile = real
            if cut and srv.after_cut:
                srv.after_cut(e)


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.tmp)
        self.src = os.path.join(self.tmp, "V1")
        os.mkdir(self.src)
        v1drop.SUPPORT = os.path.join(self.tmp, "support")
        os.mkdir(v1drop.SUPPORT)
        v1drop.SETTLE = 0.05
        self.srv = v1wifi.Server(("127.0.0.1", 0), bytes.fromhex(KEY), self.src)
        self.srv.RequestHandlerClass = Handler
        self.srv.trouble, self.srv.ranges, self.srv.after_cut = [], [], None
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()
        self.addCleanup(self.srv.server_close)
        self.addCleanup(self.srv.shutdown)

    def song(self, rel, size=300000):
        path = os.path.join(self.src, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        data = os.urandom(size)
        with open(path, "wb") as f:
            f.write(data)
        return data


class ServerTest(Base):
    def ask(self, path, nonce="1" * 32, key=KEY, sign=None, headers={}):
        sign = sign or v1wifi.mac_of(bytes.fromhex(key), "ask", path, nonce)
        r = urllib.request.Request("http://127.0.0.1:%d%s?n=%s&a=%s" % (
            self.srv.server_address[1], path, nonce, sign), headers=headers)
        try:
            with urllib.request.urlopen(r, timeout=10) as a:
                return a.status, a.read()
        except urllib.error.HTTPError as e:
            return e.code, e.read()

    def test_only_the_key_gets_an_answer(self):
        self.song("A/1.flac")
        self.assertEqual(self.ask("/list", key="ab" * 32), (403, b""))
        self.assertEqual(self.ask("/list", sign="0" * 64), (403, b""))
        self.assertEqual(self.ask("/list")[0], 200)
        self.assertEqual(self.ask("/list"), (403, b""))             # the same request again
        self.assertEqual(self.ask("/file/../../etc/passwd", "2" * 32), (404, b""))

    def test_list_is_signed_and_ranges_work(self):
        data = self.song("A/1.flac")
        _, body = self.ask("/list")
        sign, _, lines = body.decode().partition("\n")
        self.assertEqual(sign, v1wifi.mac_of(bytes.fromhex(KEY), "list", "1" * 32, lines))
        name, sha, size, path = lines.rstrip("\n").split(" ", 3)
        self.assertEqual((sha, int(size), path), (hashlib.sha256(data).hexdigest(), len(data), "A/1.flac"))
        self.assertEqual(self.ask("/file/" + name, "3" * 32), (200, data))
        self.assertEqual(self.ask("/file/" + name, "4" * 32, headers={"Range": "bytes=299990-"}),
                         (206, data[299990:]))
        self.song("A/1.flac")                                       # changed since the list
        self.assertEqual(self.ask("/file/" + name, "5" * 32)[0], 410)


@unittest.skipUnless(shutil.which("docker"), "needs docker")
class SyncTest(Base):
    @classmethod
    def setUpClass(cls):
        out = docker("run", "-d", "--rm", "--add-host", "host.docker.internal:host-gateway",
                     "alpine", "sleep", "300")
        if out.returncode:
            raise unittest.SkipTest("docker does not run: %s" % out.stdout.decode()[-200:])
        cls.box = out.stdout.decode().strip()
        cls.addClassCleanup(docker, "kill", cls.box)
        with open(SCRIPT, "rb") as f:
            docker("exec", "-i", cls.box, "sh", "-c", "cat > /v1-sync; chmod +x /v1-sync", stdin=f)

    def setUp(self):
        super().setUp()
        self.sh(SETUP)
        self.pair(KEY)

    def sh(self, script):
        p = docker("exec", self.box, "sh", "-c", script)
        self.assertEqual(p.returncode, 0, p.stdout)
        return p.stdout

    def pair(self, key):
        self.sh("printf '%%s\\nhost.docker.internal:%%d\\n' %s %d > /r/usr/data/player/sync.key"
                % (key, self.srv.server_address[1]))

    def sync(self, expect, before=""):
        p = docker("exec", self.box, "sh", "-c",
                   before + " PATH=/shim:$PATH V1_ROOT=/r sh /v1-sync")
        self.log = p.stdout.decode()
        self.assertEqual(p.returncode, expect, self.log)

    def files(self):
        out = self.sh("cd /r%s; find . -type f | sort | while read -r f; do "
                      "echo \"$(sha256sum < \"$f\" | cut -c1-64) $f\"; done" % CARD).decode()
        return {l[67:]: l[:64] for l in out.splitlines()}

    def same(self, songs):
        self.assertEqual(self.files(), {"From Mac/" + k: hashlib.sha256(v).hexdigest()
                                        for k, v in songs.items()}, self.log)

    def test_an_album_arrives_once(self):
        songs = {n: self.song(n) for n in
                 ("Bé & Co/01 - it's $(x) `y` 100%.flac", "Bé & Co/02  two  spaces.flac", "top.mp3")}
        self.sync(0)
        self.same(songs)
        self.sync(0)
        self.assertIn("nothing new", self.log)
        self.sh("rm '/r%s/From Mac/top.mp3'" % CARD)            # deleted on the V1: stays so
        os.utime(os.path.join(self.src, "top.mp3"))
        self.sync(0)
        del songs["top.mp3"]
        self.same(songs)

    def test_goes_on_after_a_cut(self):
        songs = {"A/1.flac": self.song("A/1.flac", 2000000)}
        self.srv.trouble = [("cut", 700000)]
        self.sync(0)
        self.same(songs)
        self.assertEqual(self.srv.ranges[0], None)
        self.assertRegex(self.srv.ranges[1], r"bytes=[1-9]\d{5}-")

    def test_the_mac_goes_away(self):
        songs = {n: self.song(n, 2000000) for n in ("A/1.flac", "A/2.flac", "A/3.flac")}
        self.srv.trouble = [("cut", 700000)]
        real = self.srv.key

        def gone(e):                  # after one cut nothing answers
            self.srv.key = b"x" * 32
        self.srv.after_cut = gone
        self.sync(3)
        self.assertIn("the Mac is gone", self.log)
        self.assertNotIn("A/2.flac", self.log)                  # it does not try the others
        self.assertNotIn("open", self.log)
        self.assertEqual([f.split("/")[0] for f in self.files()], [".v1-sync"])
        self.srv.key, self.srv.after_cut = real, None
        self.sync(0)
        self.same(songs)
        self.assertRegex(self.srv.ranges[1], r"bytes=[1-9]\d+-")

    def test_a_file_that_changes_does_not_stop_the_others(self):
        self.song("A/1.flac")
        songs = {"A/2.flac": self.song("A/2.flac")}
        real = self.srv.library.listing

        def listing():
            body = real()
            self.song("A/1.flac")
            return body
        self.srv.library.listing = listing
        self.sync(1)
        self.same(songs)
        self.assertEqual(v1drop.State().problems, {})

    def test_the_first_request_fails(self):
        songs = {"A/1.flac": self.song("A/1.flac")}
        self.sh("""cat > /shim/wget <<'X'
#!/bin/sh
[ -e /r/asked ] && exec /usr/bin/wget "$@"
touch /r/asked; echo "wget: No route to host"; exit 1
X
chmod +x /shim/wget""")
        self.sync(0)
        self.assertIn("No route", self.log)
        self.same(songs)

    def rescans(self):
        return self.sh("cat /r/player 2>/dev/null; rm -f /r/player").decode().splitlines()

    def test_the_player_reads_the_card_again(self):
        self.song("A/1.flac")
        self.song("A/2.flac")
        self.sync(0)
        self.assertEqual(self.rescans(), ["--ctl rescan"])      # once for the round
        self.sync(0)
        self.assertEqual(self.rescans(), [])                    # nothing new
        self.song("A/3.flac")
        self.sync(0, "touch /r/old_player;")                    # a player without the command
        self.assertIn("after its next start", self.log)
        self.assertEqual(self.rescans(), ["--ctl rescan"])

    def test_rescan_when_a_round_stops_early(self):
        self.song("A/1.flac")
        self.song("A/2.flac", 3000000)
        self.srv.trouble = [("none", 0), ("slow", 0.2)]
        self.sync(2, "(sleep 6; echo 0 > /r/sys/class/power_supply/ac/online) &")
        self.assertIn("copied in", self.log)
        self.assertIn("stopped", self.log)
        self.assertEqual(self.rescans(), ["--ctl rescan"])

    def test_no_rescan_when_the_player_stops_the_round(self):
        self.song("A/1.flac")
        self.song("A/2.flac", 3000000)
        self.srv.trouble = [("none", 0), ("slow", 0.2)]
        self.sync(2, "(sleep 6; kill -TERM $(pgrep -of 'sh /v1-sync$')) &")
        self.assertIn("copied in", self.log)
        self.assertEqual(self.rescans(), [])
        self.assertEqual(self.sh("ls /r/tmp; pgrep wget; true"), b"")   # nothing left behind

    def test_cable_out_stops_and_the_next_run_goes_on(self):
        songs = {"A/1.flac": self.song("A/1.flac", 3000000)}
        self.srv.trouble = [("slow", 0.2)]
        self.sync(2, "(sleep 2.5; echo 0 > /r/sys/class/power_supply/ac/online) &")
        self.assertIn("stopped", self.log)
        self.assertEqual([f.split("/")[0] for f in self.files()], [".v1-sync"])
        self.assertNotIn("From Mac/A/1.flac", self.files())
        self.sync(2)                                            # still no cable
        self.sh("echo 1 > /r/sys/class/power_supply/usb/online")
        self.sync(0)
        self.same(songs)
        self.assertRegex(self.srv.ranges[1], r"bytes=\d+-")

    def test_damage_is_thrown_away(self):
        songs = {"A/1.flac": self.song("A/1.flac")}
        self.srv.trouble = [("damage", 0)]
        self.sync(0)
        self.same(songs)
        self.assertIn("damaged", self.log)
        self.song("A/2.flac")
        self.srv.trouble = [("damage", 0)] * 3
        self.sync(1)
        self.same(songs)

    def test_a_different_file_is_left_alone(self):
        self.song("A/1.flac", 5000)
        self.sh("mkdir -p '/r%s/From Mac/A'; echo mine > '/r%s/From Mac/A/1.flac'" % (CARD, CARD))
        self.sync(1)
        self.assertEqual(self.files(), {"From Mac/A/1.flac": hashlib.sha256(b"mine\n").hexdigest()})

    def test_wrong_key(self):
        self.song("A/1.flac")
        self.pair("ab" * 32)
        self.sync(3)
        self.assertEqual(self.files(), {})
        self.pair(KEY)
        real, v1wifi.mac_of = v1wifi.mac_of, lambda k, *p: \
            "0" * 64 if p[0] == "list" else real(k, *p)         # a false Mac cannot sign
        self.addCleanup(setattr, v1wifi, "mac_of", real)
        self.sync(3)
        self.assertIn("not signed", self.log)
        self.assertEqual(self.files(), {})

    def test_paths_cannot_leave_the_folder(self):
        self.song("A/1.flac")
        real = v1drop.clean_part
        self.addCleanup(setattr, v1drop, "clean_part", real)
        v1drop.clean_part = lambda n: ".." if n == "A" else real(n)
        self.sync(3)
        self.assertIn("bad path", self.log)
        self.assertEqual(self.files(), {})

    def test_when_it_does_not_run(self):
        self.song("A/1.flac")
        self.sync(4, "echo 1000000 > /r/free;")
        self.sync(2, "rm /r/free; echo SCANNING > /r/wpa;")
        self.sync(2, "rm /r/wpa; echo '/dev/x /r%s exfat ro 0 0' > /r/proc/mounts;" % CARD)
        self.sync(3, "echo '/dev/x /r%s exfat rw 0 0' > /r/proc/mounts; rm /r/usr/data/player/sync.key;" % CARD)
        self.assertEqual(self.files(), {})

    def test_address_goes_back(self):
        self.song("A/1.flac")
        self.sync(0)
        self.assertEqual(self.sh("cat /r/calls; ls /r/tmp; ls /r/addr 2>/dev/null; true").decode().split("\n")[:-1],
                         ["ifconfig wlan0", "udhcpc", "ifconfig wlan0 10.0.0.9 netmask 255.255.255.0",
                          "ifconfig wlan0",
                          "ifconfig wlan0 0.0.0.0"])
        self.sh("echo 10.0.0.5 > /r/addr; : > /r/calls")        # an address somebody else set
        self.sync(0)
        self.assertEqual(self.sh("cat /r/calls /r/addr"), b"ifconfig wlan0\n10.0.0.5\n")


if __name__ == "__main__":
    unittest.main()
