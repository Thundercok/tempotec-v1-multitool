#!/usr/bin/python3
"""Tests for v1drop.py against a fake adb. No device, no ~/Music, no ~/Library.

Run: /usr/bin/python3 host/v1drop/test_v1drop.py
"""
import ast
import contextlib
import errno
import io
import json
import os
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile
import unicodedata
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.dont_write_bytecode = True
sys.path.insert(0, HERE)
import v1drop  # noqa: E402

# A V1 made of a temp folder. Like the real adbd it never returns the remote
# exit code, answers with CRLF, and refuses commands over 4096 bytes.
FAKE_ADB = "#!" + sys.executable + r''' -IS
import os, stat, sys, time           # few imports: this starts hundreds of times
T = os.environ["FAKE_V1"]
ROOT = T + "/dev"
mode = eval(open(T + "/mode").read())
def put(**kw):
    mode.update(kw); open(T + "/mode", "w").write(repr(mode))
args = sys.argv[1:]
with open(T + "/calls.log", "a") as f:
    f.write(repr(args) + "\n")
if not stat.S_ISCHR(os.fstat(0).st_mode):
    open(T + "/bad-stdin", "w").close()
assert args[:2] == ["-s", "ingenic_2233"], args
args = args[2:]
if mode.get("unplugged"):
    print("error: device 'ingenic_2233' not found"); sys.exit(1)
if args == ["get-state"]:
    print("device"); sys.exit(0)
if args[0] == "push":
    src, dst = args[1:]
    assert os.path.isabs(src) and dst.startswith("/usr/data/mnt/sd_0/"), args
    data = open(src, "rb").read()
    n = mode.get("pushes", 0) + 1
    put(pushes=n)
    time.sleep(mode.get("slow", 0))
    if n == mode.get("pull_at"):
        put(unplugged=True)
        open(ROOT + dst, "wb").write(data[:len(data) // 2])
        print("adb: error: failed to copy: EOF"); sys.exit(1)
    if n <= mode.get("corrupt", 0):
        data = b"\xff" + data[1:]
    if n == mode.get("fail_at"):
        print("adb: error: failed to copy: I/O error"); sys.exit(1)
    open(ROOT + dst, "wb").write(data)
    if mode.get("appear"):
        open(ROOT + mode["appear"], "wb").write(b"theirs")
    if mode.get("eject"):
        open(T + "/mounts", "w").write("rootfs / rootfs rw 0 0\n")
    print("1 file pushed"); sys.exit(0)
assert args[0] == "shell" and len(args) == 2, args
cmd = args[1]
assert len(cmd.encode()) < 4096
if mode.get("hang"):
    time.sleep(30)
if mode.get("lose_mv") and "mv " in cmd:
    put(lose_mv=False)
    lose = True
else:
    lose = False
real = cmd.replace("/usr/data/mnt/sd_0", ROOT + "/usr/data/mnt/sd_0") \
          .replace("' " + ROOT + "/usr", "' /usr").replace("/proc/mounts", T + "/mounts")
env = {"PATH": sys.argv[0] + "-shims:/sbin:/usr/bin:/bin", "LC_ALL": "C", "T": T}
os.chdir("/")
r, w = os.pipe()
if os.fork() == 0:
    os.dup2(w, 1); os.dup2(w, 2); os.close(r); os.close(w)
    os.execve("/bin/dash", ["dash", "-c", real], env)
os.close(w)
out = open(r, "rb").read()
if lose:
    sys.exit(0)
sys.stdout.buffer.write(out.replace(ROOT.encode(), b"").replace(b"\n", b"\r\n"))
'''

DF = '''#!/bin/sh
echo "Filesystem           1K-blocks      Used Available Use% Mounted on"
echo "/dev/mmcblk0p1       125000000 100000000 $(cat "$T/free") 80% /usr/data/mnt/sd_0"
'''

MOUNTS = "rootfs / rootfs rw 0 0\nubi0:data /usr/data ubifs rw,relatime 0 0\n"
CARD_LINE = "/dev/mmcblk0p1 /usr/data/mnt/sd_0 exfat %s,relatime,iocharset=utf8 0 0\n"


class Base(unittest.TestCase):
    # One fake for all tests: macOS checks every new executable, which is slow.
    @classmethod
    def setUpClass(cls):
        tools = tempfile.mkdtemp(prefix="v1drop-test-")
        cls.addClassCleanup(shutil.rmtree, tools, True)
        cls.adb = tools + "/adb"
        os.mkdir(cls.adb + "-shims")
        for path, text in ((cls.adb, FAKE_ADB), (cls.adb + "-shims/df", DF)):
            with open(path, "w") as f:
                f.write(text)
            os.chmod(path, 0o755)

    def setUp(self):
        self.t = os.path.realpath(tempfile.mkdtemp(prefix="v1drop-test-"))
        self.addCleanup(shutil.rmtree, self.t, True)
        self.src = self.t + "/Music V1"
        self.dest = self.t + "/dev" + v1drop.DEST
        os.environ["FAKE_V1"] = self.t
        for d in (self.src, self.t + "/dev" + v1drop.CARD):
            os.makedirs(d)
        self.mode()
        self.card("rw")
        self.free(50000000)
        self.notes, self.launch = [], []
        for name, value in (("SUPPORT", self.t + "/support"), ("AGENTS", self.t + "/agents"),
                            ("SETTLE", 0.0), ("notify", self.notes.append),
                            ("launchctl", lambda *a: self.launch.append(a) or 0)):
            self.addCleanup(setattr, v1drop, name, getattr(v1drop, name))
            setattr(v1drop, name, value)

    def tearDown(self):
        self.assertFalse(os.path.exists(self.t + "/bad-stdin"), "adb got a stdin that can block")

    def mode(self, **kw):
        with open(self.t + "/mode", "w") as f:
            f.write(repr(kw))

    def card(self, how):
        with open(self.t + "/mounts", "w") as f:
            f.write(MOUNTS + (CARD_LINE % how if how else ""))

    def free(self, kb):
        with open(self.t + "/free", "w") as f:
            f.write(str(kb))

    def song(self, rel, data=None):
        path = os.path.join(self.src, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data if data is not None else rel.encode() * 50)
        return path

    def on_v1(self, rel, data):
        path = os.path.join(self.dest, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)

    def run_it(self, *args):
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            code = v1drop.main(["--source", self.src, "--adb", self.adb] + list(args))
        self.out = out.getvalue()
        return code

    def files(self):
        return sorted(os.path.relpath(os.path.join(d, f), self.dest)
                      for d, _, fs in os.walk(self.dest) for f in fs)

    def read(self, rel):
        with open(os.path.join(self.dest, rel), "rb") as f:
            return f.read()

    def calls(self):
        try:
            with open(self.t + "/calls.log") as f:
                return [ast.literal_eval(line)[2:] for line in f]
        except FileNotFoundError:
            return []

    def state(self):
        with open(self.t + "/support/state.json") as f:
            return json.load(f)


class Copying(Base):
    def test_copies_once(self):
        self.song("Album/01 One.flac")
        self.song("Album/02 Two.MP3")
        self.assertEqual(self.run_it(), 0, self.out)
        self.assertEqual(self.files(), ["Album/01 One.flac", "Album/02 Two.MP3"])
        self.assertEqual(self.read("Album/01 One.flac"), b"Album/01 One.flac" * 50)
        self.assertIn("Folders", self.out)
        self.assertIn("next start", self.out)
        self.assertEqual(self.notes, ["2 files copied to the V1."])
        self.assertEqual(self.state()["parts"], [])
        before = len(self.calls())
        self.assertEqual(self.run_it(), 0)
        self.assertIn("Nothing new", self.out)
        self.assertEqual(len(self.calls()), before, "nothing pending must not call adb")
        self.assertEqual(len(self.notes), 1)

    def test_push_goes_to_part_then_synced_before_md5_and_mv(self):
        self.song("a.flac")
        self.run_it()
        kinds = [c[-1] if c[0] == "push" else next(
            (k for k in ("mkdir", "mv ", "md5sum", "sync;") if k in c[1]), "")
            for c in self.calls() if c[0] in ("push", "shell")]
        kinds = [k for k in kinds if k]
        self.assertEqual(kinds, ["mkdir", v1drop.DEST + "/a.flac.part", "sync;", "md5sum", "mv "])

    def test_which_files(self):
        for f in ("A/1.flac", "A/1.lrc", "A/a.cue", "A/cover.jpg", "A/back.PNG", "A/x.wav",
                  "A/y.aif", "A/z.aiff", "list.m3u", "list.m3u8"):
            self.song(f)
        wanted = self.files_in_source()
        for f in ("A/.hidden.flac", ".Trash/x.flac", "photos/me.jpg", "A/notes.txt", "A/no.m4a",
                  "A/no.opus", "A/half.flac.crdownload", "A/ff.flac.part", "S.flac.download/S.flac"):
            self.song(f)
        self.song("A/ff.flac")          # Firefox: placeholder beside ff.flac.part
        self.song("A/empty.flac", b"")
        os.symlink(self.src + "/A", self.src + "/loop")
        self.assertEqual(self.run_it(), 0, self.out)
        self.assertEqual(self.files(), wanted)
        self.assertRegex(self.out, r"(?s)cannot play.*A/no\.m4a.*A/no\.opus")
        self.assertRegex(self.out, r"(?s)Still being written.*A/empty\.flac")
        self.assertIn("1 link skipped", self.out)

    def files_in_source(self):
        return sorted(os.path.relpath(os.path.join(d, f), self.src)
                      for d, _, fs in os.walk(self.src) for f in fs)

    def test_file_still_growing(self):
        path = self.song("a.flac")
        self.song("b.flac")
        real = v1drop.time.sleep

        def grow(_):
            with open(path, "ab") as f:
                f.write(b"more")
        v1drop.time.sleep = grow
        try:
            self.assertEqual(self.run_it(), 0, self.out)
        finally:
            v1drop.time.sleep = real
        self.assertEqual(self.files(), ["b.flac"])
        self.run_it()
        self.assertEqual(self.files(), ["a.flac", "b.flac"])

    def test_deleted_on_v1_stays_deleted(self):
        path = self.song("a.flac")
        self.run_it()
        os.remove(self.dest + "/a.flac")
        self.assertEqual(self.run_it(), 0)
        self.assertEqual(self.files(), [])
        os.utime(path, (1, 1))              # same content, new date
        self.assertEqual(self.run_it(), 0)
        self.assertEqual(self.files(), [])
        self.assertEqual(self.run_it("--again"), 0, self.out)
        self.assertEqual(self.files(), ["a.flac"])
        self.assertEqual(self.run_it("--again"), 0)
        self.assertIn("already there", self.out)

    def test_same_file_there_already(self):
        self.song("a.flac", b"same")
        self.on_v1("a.flac", b"same")
        self.assertEqual(self.run_it(), 0, self.out)
        self.assertIn("already there", self.out)
        self.assertFalse([c for c in self.calls() if c[0] == "push"])

    def test_different_file_is_left_alone(self):
        for n, theirs in enumerate((b"other", b"diff")):     # other size, same size
            with self.subTest(theirs):
                name = "a%d.flac" % n
                self.song(name, b"mine")
                self.on_v1(name, theirs)
                self.assertEqual(self.run_it(), 1)
                self.assertEqual(self.read(name), theirs)
                self.assertIn("a different file", self.out)
        self.assertEqual(self.notes, [])
        before = len(self.calls())
        self.run_it("--auto")
        self.assertEqual(len(self.calls()), before, "automatic mode must not ask again")
        self.assertEqual(self.run_it("--status"), 0)
        self.assertIn("a different file", self.out)


class Trouble(Base):
    def test_unplugged(self):
        self.song("a.flac")
        self.mode(unplugged=True)
        self.assertEqual(self.run_it(), 3)
        self.assertIn("not attached", self.out)
        self.assertEqual(self.run_it("--auto"), 3)
        self.assertEqual(self.out, "")

    def test_cable_pulled_then_resumed(self):
        for n in "abc":
            self.song(n + ".flac")
        self.mode(pull_at=2)
        self.assertEqual(self.run_it(), 3, self.out)
        self.assertIn("unplugged", self.out)
        self.assertIn("2 files not copied yet", self.out)
        self.assertEqual(self.files(), ["a.flac", "b.flac.part"])
        self.assertLess(len(self.read("b.flac.part")), 300)
        self.on_v1("zz.flac.part", b"not ours")
        self.mode()
        self.assertEqual(self.run_it(), 0, self.out)
        self.assertEqual(self.files(), ["a.flac", "b.flac", "c.flac", "zz.flac.part"])
        self.assertEqual(self.read("b.flac"), b"b.flac" * 50)

    def test_unknown_part_is_not_touched(self):
        self.song("a.flac")
        self.on_v1("a.flac.part", b"not ours")
        self.assertEqual(self.run_it(), 1)
        self.assertEqual(self.files(), ["a.flac.part"])
        self.assertEqual(self.read("a.flac.part"), b"not ours")

    def test_corrupted_once_is_sent_again(self):
        self.song("a.flac")
        self.mode(corrupt=1)
        self.assertEqual(self.run_it(), 0, self.out)
        self.assertEqual(self.read("a.flac"), b"a.flac" * 50)

    def test_always_corrupted(self):
        for n in "abcde":
            self.song(n + ".flac")
        self.mode(corrupt=99)
        self.assertEqual(self.run_it(), 1)
        self.assertIn("damaged", self.out)
        self.assertIn("Three failures", self.out)
        self.assertEqual(self.files(), [])
        self.assertEqual(self.state()["done"], {})
        self.assertEqual(self.state()["parts"], [])

    def test_failed_push_with_v1_still_there(self):
        self.song("a.flac")
        self.mode(fail_at=1)
        self.assertEqual(self.run_it(), 0, self.out)
        self.assertEqual(self.files(), ["a.flac"])

    def test_answer_to_mv_lost(self):
        self.song("a.flac")
        self.mode(lose_mv=True)
        self.assertEqual(self.run_it(), 0, self.out)
        self.assertEqual(self.files(), ["a.flac"])
        self.assertEqual(self.state()["parts"], [])

    def test_file_appears_on_v1_during_the_copy(self):
        self.song("a.flac")
        self.mode(appear="/usr/data/mnt/sd_0/From Mac/a.flac")
        self.assertEqual(self.run_it(), 1)
        self.assertIn("appeared", self.out)
        self.assertEqual(self.files(), ["a.flac"])
        self.assertEqual(self.read("a.flac"), b"theirs")

    def test_card_goes_away_during_the_copy(self):
        self.song("a.flac")
        self.mode(eject=True)
        self.assertEqual(self.run_it(), 4, self.out)
        self.assertEqual(self.files(), ["a.flac.part"])
        self.card("rw")
        self.mode()
        self.assertEqual(self.run_it(), 0, self.out)
        self.assertEqual(self.files(), ["a.flac"])

    def test_no_card_or_read_only(self):
        self.song("a.flac")
        for how, text in (("", "no card"), ("ro", "read-only")):
            with self.subTest(how):
                self.card(how)
                self.assertEqual(self.run_it(), 4)
                self.assertIn(text, self.out)
                self.assertFalse(os.path.exists(self.dest))
        self.card("rw")
        self.assertEqual(self.run_it(), 0, self.out)

    def test_writes_are_guarded_by_the_mount(self):
        self.card("ro")
        v1 = v1drop.V1(self.adb, v1drop.SERIAL)
        with self.assertRaises(v1drop.Stop):
            v1.change("touch %s/x" % v1drop.CARD)
        self.card("rw")
        self.assertEqual(v1.change("false")[0], 1)      # the marker brings the exit code

    def test_card_full(self):
        self.song("a.flac")
        self.free(1024 * 1024)              # exactly 1 GB: nothing may be added
        self.assertEqual(self.run_it(), 5)
        self.assertIn("full", self.out)
        self.assertEqual(self.files(), [])

    def test_hang_is_cut_off(self):
        self.song("a.flac")
        self.mode(hang=True)
        self.addCleanup(setattr, v1drop, "SHORT", v1drop.SHORT)
        v1drop.SHORT = 1
        self.assertEqual(self.run_it(), 1)
        self.assertIn("no answer", self.out)

    def test_broken_state_stops(self):
        self.song("a.flac")
        os.makedirs(v1drop.SUPPORT)
        with open(v1drop.SUPPORT + "/state.json", "w") as f:
            f.write("{oops")
        self.assertEqual(self.run_it(), 2)
        self.assertEqual(self.calls(), [])

    def test_no_source_folder(self):
        os.rmdir(self.src)
        self.assertEqual(self.run_it(), 2)
        self.assertIn("mkdir -p", self.out)

    def test_two_runs(self):
        self.song("a.flac")
        self.mode(slow=2)
        code = ("import sys; sys.path.insert(0, %r); sys.dont_write_bytecode = True; import v1drop;"
                "v1drop.SUPPORT = %r; v1drop.SETTLE = 0; v1drop.notify = print;"
                "sys.exit(v1drop.main(['--source', %r, '--adb', %r]))"
                % (HERE, v1drop.SUPPORT, self.src, self.adb))
        first = subprocess.Popen(["/usr/bin/python3", "-c", code], stdout=subprocess.PIPE)
        for _ in range(200):
            if any(c[0] == "push" for c in self.calls()):
                break
            v1drop.time.sleep(0.05)
        self.assertEqual(self.run_it(), 6)
        self.assertIn("Another v1drop", self.out)
        out = first.communicate(timeout=20)[0]
        self.assertEqual(first.returncode, 0, out)
        self.assertEqual(self.files(), ["a.flac"])


class Names(Base):
    def test_hostile_names(self):
        names = ["it's $HOME `id` & \"x\"; rm -rf *.flac", "new\nline.flac", "-rf.flac",
                 "back\\slash.flac", "100% #1 (a) [b] {c} !~.flac", "emoji 🎧.flac",
                 "$(touch pwned)/R.E.M./a, b.flac", "== .flac"]
        for n in names:
            self.song(n)
        self.assertEqual(self.run_it(), 0, self.out)
        self.assertEqual(self.files(), sorted([
            "it's $HOME `id` & _x_; rm -rf _.flac", "new_line.flac", "-rf.flac",
            "back_slash.flac", "100% #1 (a) [b] {c} !~.flac", "emoji 🎧.flac",
            "$(touch pwned)/R.E.M_/a, b.flac", "== .flac"]))
        for n in names:
            with open(os.path.join(self.src, n), "rb") as f:
                clean = "/".join(v1drop.clean_part(p) for p in n.split("/"))
                self.assertEqual(self.read(clean), f.read())
        self.assertNotIn("new\nline", self.out)

    def test_vietnamese_nfd_becomes_nfc(self):
        nfc = "Sơn Tùng/Chúng Ta Của Hiện Tại – Đường.flac"
        self.song(unicodedata.normalize("NFD", nfc))
        self.assertEqual(self.run_it(), 0, self.out)
        self.assertEqual(self.files(), [nfc])       # exact code points, not just equal looks
        self.run_it()
        self.assertIn("Nothing new", self.out)

    def test_names_that_collide(self):
        self.song("A/x?.flac")
        self.song("A/x*.flac")
        self.song("A/ok.flac")
        self.assertEqual(self.run_it(), 1)
        self.assertEqual(self.files(), ["A/ok.flac"])
        self.assertIn("same name on the card", self.out)

    def test_case_collision_keeps_the_finished_one(self):
        def item(rel):
            return v1drop.Item(rel, "", v1drop.DEST + "/" + rel, 1, 1, ())
        items = [item("Album/Đêm.flac"), item("album/đÊM.FLAC"), item("b.flac")]
        self.assertEqual(set(v1drop.name_problems(items, {})), {"Album/Đêm.flac", "album/đÊM.FLAC"})
        done = {"Album/Đêm.flac": {"remote": v1drop.DEST + "/Album/Đêm.flac"}}
        self.assertEqual(set(v1drop.name_problems(items, done)), {"album/đÊM.FLAC"})

    def test_long_names(self):
        self.song("ế" * 60 + ".flac")               # 185 bytes: copied, with a warning
        try:
            self.song("ế" * 90 + ".flac")           # 275 bytes: too long for the card
        except OSError as e:                        # Linux file systems stop at 255 bytes
            if e.errno != errno.ENAMETOOLONG:
                raise
            self.skipTest("this file system cannot hold a 275-byte name (macOS can)")
        self.assertEqual(self.run_it(), 1)
        self.assertEqual(self.files(), ["ế" * 60 + ".flac"])
        self.assertIn("may not open", self.out)
        self.assertIn("too long", self.out)


class Modes(Base):
    def test_dry_run_changes_nothing(self):
        self.song("a.flac")
        self.assertEqual(self.run_it("--dry-run"), 0)
        self.assertIn("would copy From Mac/a.flac", self.out)
        self.assertEqual(self.calls(), [])
        self.assertFalse(os.path.exists(v1drop.SUPPORT))

    def test_status(self):
        self.song("a.flac")
        self.assertEqual(self.run_it("--status"), 0)
        self.assertRegex(self.out, r"Waiting: +1 file")
        self.assertIn("51.2 GB free", self.out)
        self.assertFalse(os.path.exists(v1drop.SUPPORT))

    def test_auto_gives_up_after_three_tries(self):
        self.song("a.flac")
        self.mode(corrupt=99)
        for _ in range(3):
            self.assertEqual(self.run_it("--auto"), 1)
        before = len(self.calls())
        self.run_it("--auto")
        self.assertEqual(len(self.calls()), before)
        self.mode()
        self.assertEqual(self.run_it(), 0, self.out)

    def test_install_and_uninstall(self):
        self.assertEqual(self.run_it("--install"), 0, self.out)
        path = v1drop.AGENTS + "/com.tempotec.v1.drop.plist"
        with open(path, "rb") as f:
            p = plistlib.load(f)
        self.assertEqual(p["StartInterval"], 60)
        self.assertNotIn("LaunchEvents", p)
        self.assertNotIn("KeepAlive", p)
        self.assertEqual(p["ProgramArguments"][1], v1drop.SUPPORT + "/v1drop.py")
        with open(v1drop.__file__, "rb") as a, open(v1drop.SUPPORT + "/v1drop.py", "rb") as b:
            self.assertEqual(a.read(), b.read())
        self.assertEqual([c[0] for c in self.launch], ["bootout", "bootstrap"])
        self.assertEqual(self.run_it("--uninstall"), 0)
        self.assertFalse(os.path.exists(path))
        self.assertEqual(self.calls(), [])

    def test_command_line(self):
        out = subprocess.run(["/usr/bin/python3", os.path.join(HERE, "v1drop.py"), "--help"],
                             stdout=subprocess.PIPE, check=True, env={}).stdout.decode()
        self.assertTrue(re.search(r"Exit codes", out))


if __name__ == "__main__":
    unittest.main()
