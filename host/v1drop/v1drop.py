#!/usr/bin/python3
"""v1drop: copy new music from the Mac to a TempoTec V1 over USB (ADB).

It only adds files. It never deletes or replaces anything on the V1 except its
own unfinished "<name>.part" copies. Python 3.9 standard library only.
"""
import argparse
import collections
import fcntl
import hashlib
import json
import os
import plistlib
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import time
import unicodedata

CARD = "/usr/data/mnt/sd_0"
DEST = CARD + "/From Mac"
SERIAL = "ingenic_2233"
SOURCE = os.path.expanduser("~/Music/V1")
SUPPORT = os.path.expanduser("~/Library/Application Support/V1Drop")
AGENTS = os.path.expanduser("~/Library/LaunchAgents")
LABEL = "com.tempotec.v1.drop"
INTERVAL = 60                       # seconds between automatic checks

# What the player opens: lib_is_audio() in player/src/library.c.
AUDIO = {".flac", ".mp3", ".wav", ".aif", ".aiff"}
TEXT = {".lrc", ".cue", ".m3u", ".m3u8"}
IMAGE = {".jpg", ".jpeg", ".png"}   # copied only from a folder that has songs
UNPLAYABLE = {".m4a", ".m4b", ".m4p", ".aac", ".alac", ".ogg", ".oga", ".opus",
              ".ape", ".wma", ".wv", ".dsf", ".dff", ".mpc", ".tta", ".caf", ".mka"}
UNFINISHED = (".part", ".crdownload", ".download", ".partial", ".aria2", ".tmp")

KEEP_FREE = 1 << 30
SETTLE = 3.0                        # a file must not change for this long
SHORT = 20                          # timeout for a small adb command, seconds
SLOW_RATE = 500000                  # bytes/s used to size the long timeouts
MAX_REMOTE_CMD = 3900               # the old adbd takes at most 4096 bytes
MAX_REMOTE_PATH = 1000              # the sync protocol takes at most 1024
AUTO_TRIES = 3                      # automatic mode gives up on a file after this
LOG_MAX = 512 * 1024

OK, PROBLEMS, SETUP, NO_V1, NO_CARD, FULL, BUSY = range(7)


class Stop(Exception):
    """Ends the run. code is the exit code."""
    def __init__(self, code, message):
        super().__init__(message)
        self.code = code


class Problem(Exception):
    """This file was not copied. final: trying again will not help."""
    def __init__(self, message, final=False):
        super().__init__(message)
        self.final = final


class AdbError(Exception):
    pass


# ---------------------------------------------------------------- names

def show(text):
    """A name that is safe to print (no control characters)."""
    return "".join(c if c.isprintable() else "?" for c in text)


def clean_part(name):
    """One file or folder name as it will be on the exFAT card."""
    name = unicodedata.normalize("NFC", name)
    name = re.sub(r'[\x00-\x1f\x7f\\/:*?"<>|]', "_", name)
    return re.sub(r"[. ]+$", "_", name)


def fold(path):
    """Compare key: exFAT ignores case, one character at a time."""
    return "".join(c.upper() if len(c.upper()) == 1 else c for c in path)


def quote(text):
    return "'" + text.replace("'", "'\\''") + "'"


def plural(n, word="file"):
    return "%d %s%s" % (n, word, "" if n == 1 else "s")


def mb(size):
    return "%.1f GB" % (size / 1e9) if size >= 1e9 else "%.1f MB" % (size / 1e6)


# ---------------------------------------------------------------- the Mac side

Item = collections.namedtuple("Item", "rel local remote size mtime sig")


def signature(st):
    return (st.st_size, st.st_mtime_ns, st.st_ctime_ns, st.st_ino)


class Scan:
    def __init__(self, source):
        self.items = []             # files to have on the V1
        self.unplayable = []        # audio the player cannot open
        self.waiting = []           # empty or still downloading
        self.notes = []             # things worth one line
        self.links = 0
        try:
            os.listdir(source)
        except OSError as e:
            raise Stop(SETUP, "Cannot read %s: %s" % (show(source), e.strerror))
        for folder, dirs, files in os.walk(source, onerror=self._unreadable):
            self.links += sum(os.path.islink(os.path.join(folder, d)) for d in dirs)
            dirs[:] = sorted(d for d in dirs if d[0] != "." and
                             not d.lower().endswith(UNFINISHED))
            self._folder(source, folder, sorted(files))
        if self.links:
            self.notes.append("%s skipped: links are not followed" % plural(self.links, "link"))

    def _unreadable(self, e):
        self.notes.append("cannot read folder %s: %s" % (show(e.filename or "?"), e.strerror))

    def _folder(self, source, folder, files):
        lower = {f.lower() for f in files}
        has_song = any(os.path.splitext(f)[1] in AUDIO for f in lower if f[0] != ".")
        for name in files:
            ext = os.path.splitext(name)[1].lower()
            local = os.path.join(folder, name)
            rel = unicodedata.normalize("NFC", os.path.relpath(local, source))
            if name[0] == ".":
                continue
            if ext in UNPLAYABLE:
                self.unplayable.append(rel)
                continue
            if not (ext in AUDIO or ext in TEXT or (ext in IMAGE and has_song)):
                continue
            try:
                st = os.lstat(local)
            except OSError:
                continue
            if stat.S_ISLNK(st.st_mode):
                self.links += 1
                continue
            if not stat.S_ISREG(st.st_mode):
                continue
            if st.st_size == 0 or any(name.lower() + u in lower for u in UNFINISHED):
                self.waiting.append(rel)
                continue
            remote = DEST + "/" + "/".join(clean_part(p) for p in rel.split("/"))
            self.items.append(Item(rel, local, remote, st.st_size, st.st_mtime_ns, signature(st)))


def name_problems(items, done):
    """{rel: reason} for files whose name cannot be used on the card."""
    bad, groups = {}, collections.defaultdict(list)
    for it in items:
        groups[fold(it.remote)].append(it)
        longest = max(len((p + ".part").encode("utf-8", "replace")) for p in it.remote.split("/"))
        path = (it.remote + ".part").encode("utf-8", "replace")
        if longest > 255 or len(path) > MAX_REMOTE_PATH or len(quote(it.remote)) > 3 * MAX_REMOTE_PATH:
            bad[it.rel] = "the name is too long for the card"
    for group in groups.values():
        if len(group) < 2:
            continue
        kept = [it for it in group if done.get(it.rel, {}).get("remote") == it.remote]
        for it in group:
            if it in kept[:1]:
                continue
            other = next(o for o in (kept or group) if o is not it)
            bad[it.rel] = "same name on the card as %s" % show(other.rel)
    return bad


def name_warnings(items):
    """The player cuts names at 127 bytes and skips paths over 511."""
    return [it.rel for it in items if os.path.splitext(it.rel)[1].lower() in AUDIO and
            (len(it.remote.encode("utf-8", "replace")) > 511 or
             any(len(p.encode("utf-8", "replace")) > 127 for p in it.remote.split("/")))]


def md5_of(path):
    h = hashlib.md5()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def unchanged(item):
    try:
        return signature(os.lstat(item.local)) == item.sig
    except OSError:
        return False


# ---------------------------------------------------------------- saved state

class State:
    """What is finished. Losing it would bring deleted songs back, so a broken
    file stops the run instead of counting as empty."""
    def __init__(self):
        self.path = os.path.join(SUPPORT, "state.json")
        self.done, self.problems, self.parts = {}, {}, []
        try:
            with open(self.path, encoding="utf-8") as f:
                data = json.load(f)
            self.done, self.problems, self.parts = data["done"], data["problems"], data["parts"]
            if not (isinstance(self.done, dict) and isinstance(self.problems, dict) and
                    isinstance(self.parts, list)):
                raise ValueError("wrong layout")
        except FileNotFoundError:
            pass
        except (OSError, ValueError, KeyError, TypeError) as e:
            raise Stop(SETUP, "Cannot read %s (%s). Fix it, or delete it to compare everything "
                       "with the V1 again (songs you deleted there would come back)."
                       % (self.path, e))

    def save(self):
        tmp = self.path + ".new"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump({"version": 1, "done": self.done, "problems": self.problems,
                       "parts": self.parts}, f, ensure_ascii=True, indent=0)
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp, self.path)

    def is_done(self, it):
        d = self.done.get(it.rel)
        return bool(d) and d["size"] == it.size and d["mtime"] == it.mtime

    def finish(self, it, md5):
        self.done[it.rel] = {"size": it.size, "mtime": it.mtime, "md5": md5, "remote": it.remote}
        self.problems.pop(it.rel, None)
        self.save()

    def problem(self, it, reason, final):
        old = self.problems.get(it.rel, {})
        same = old.get("size") == it.size and old.get("mtime") == it.mtime
        self.problems[it.rel] = {"size": it.size, "mtime": it.mtime, "reason": reason,
                                 "final": final, "tries": (old.get("tries", 0) if same else 0) + 1}
        self.save()

    def given_up(self, it):
        p = self.problems.get(it.rel)
        return bool(p) and p["size"] == it.size and p["mtime"] == it.mtime and \
            (p["final"] or p["tries"] >= AUTO_TRIES)


# ---------------------------------------------------------------- the V1 side

def find_adb(given=None):
    for c in (given, shutil.which("adb"), "/opt/homebrew/bin/adb", "/usr/local/bin/adb",
              os.path.expanduser("~/Library/Android/sdk/platform-tools/adb")):
        if c and os.access(c, os.X_OK) and os.path.isfile(c):
            return os.path.abspath(c)
        if c and c == given:
            break
    raise Stop(SETUP, "adb not found. Install it with: brew install android-platform-tools")


Facts = collections.namedtuple("Facts", "mounted writable free size part_size")
MISSING, NOT_FILE = -1, -2
GUARD = "grep -q ' %s [^ ]* rw[, ]' /proc/mounts || exit 9; " % CARD


def ls_size(text):
    """Size from one `ls -ld` line."""
    f = text.split()
    if len(f) < 5:
        return MISSING
    return int(f[4]) if f[0].startswith("-") and f[4].isdigit() else NOT_FILE


class V1:
    def __init__(self, adb, serial):
        self.adb, self.serial = adb, serial

    def call(self, args, timeout):
        # Output goes to a file, not a pipe: an adb server started by this call
        # could hold a pipe open and block us.
        with tempfile.TemporaryFile() as out:
            try:
                p = subprocess.run([self.adb, "-s", self.serial] + args, timeout=timeout,
                                   stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT)
            except subprocess.TimeoutExpired:
                raise AdbError("adb %s gave no answer in %d s" % (args[0], timeout))
            except OSError as e:
                raise AdbError("cannot run adb: %s" % e)
            out.seek(0)
            return p.returncode, out.read().decode("utf-8", "replace").replace("\r", "")

    def attached(self):
        try:
            code, out = self.call(["get-state"], SHORT)
        except AdbError:
            return False
        return code == 0 and out.split()[-1:] == ["device"]

    def sh(self, script, timeout=None):
        """Run script on the V1. The exit code comes back in a marker line,
        because this adbd does not return it."""
        mark = "V1DROP" + os.urandom(6).hex()
        cmd = "( %s ) </dev/null; r=$?; echo; echo %s $r" % (script, mark)
        if len(cmd.encode("utf-8", "replace")) > MAX_REMOTE_CMD:
            raise Problem("the name is too long to send", True)
        _, out = self.call(["shell", cmd], timeout or SHORT)
        m = re.search(r"\n%s (\d+)\s*$" % mark, out)
        if not m:
            raise AdbError("the V1 did not finish a command")
        return int(m.group(1)), out[:m.start()]

    def facts(self, path):
        _, out = self.sh("p=%s; cat /proc/mounts; echo ==; df -k %s; echo ==; "
                         "ls -ld \"$p\" 2>/dev/null; echo ==; ls -ld \"$p.part\" 2>/dev/null"
                         % (quote(path), CARD))
        part = re.split(r"(?m)^==$", out)
        if len(part) != 4:
            raise AdbError("the V1 gave an answer I cannot read")
        mounts = [l.split() for l in part[0].splitlines()]
        mounts = [m for m in mounts if len(m) >= 4 and m[1] == CARD]
        df = part[1].split()        # ... available use% mount-point, perhaps on two lines
        free = int(df[-3]) * 1024 if len(df) > 3 and df[-1] == CARD and df[-3].isdigit() else None
        return Facts(bool(mounts), bool(mounts) and "rw" in mounts[-1][3].split(","), free,
                     ls_size(part[2]), ls_size(part[3]))

    def ready(self, path):
        f = self.facts(path)
        if not f.mounted:
            raise Stop(NO_CARD, "The V1 has no card mounted at %s." % CARD)
        if not f.writable:
            raise Stop(NO_CARD, "The V1's card is read-only.")
        if f.free is None:
            raise AdbError("cannot read the free space on the card")
        return f

    def change(self, script, timeout=None):
        """sh() for commands that write: the card must be mounted read-write."""
        code, out = self.sh(GUARD + script, timeout)
        if code == 9:
            raise Stop(NO_CARD, "The V1's card went away.")
        return code, out

    def md5(self, path, size):
        _, out = self.sh("md5sum %s" % quote(path), long_time(size))
        m = re.search(r"\b[0-9a-f]{32}\b", out)
        if not m:
            raise AdbError("cannot read the file back from the card")
        return m.group(0)


def long_time(size):
    return 60 + size // SLOW_RATE


class Copier:
    def __init__(self, v1, state):
        self.v1, self.state = v1, state

    def drop_part(self, part):
        """Remove one .part that the state file says is ours."""
        if part.endswith(".part") and part.startswith(DEST + "/"):
            code, _ = self.v1.change("rm -f %s" % quote(part))
            if code:
                raise AdbError("cannot remove %s" % show(part))
        self.state.parts.remove(part)
        self.state.save()

    def copy(self, it):
        """Returns True if copied, False if the same file was there already."""
        v1, part = self.v1, it.remote + ".part"
        f = v1.ready(it.remote)
        if f.size == NOT_FILE:
            raise Problem("a folder with this name is on the V1", True)
        if f.size != MISSING:
            here = md5_of(it.local) if f.size == it.size else None
            if here is None or v1.md5(it.remote, it.size) != here:
                raise Problem("a different file with this name is on the V1; left alone", True)
            if not unchanged(it):
                raise Problem("still changing on the Mac")
            self.state.finish(it, here)
            return False
        if f.part_size != MISSING:
            if part not in self.state.parts:
                raise Problem("an unknown %s.part is on the V1; left alone"
                              % show(os.path.basename(it.remote)), True)
            self.drop_part(part)
        if f.free - it.size < KEEP_FREE:
            raise Stop(FULL, "The card is full: %s free, and 1 GB must stay free." % mb(f.free))

        here = md5_of(it.local)
        if part not in self.state.parts:
            self.state.parts.append(part)
            self.state.save()
        code, _ = v1.change("mkdir -p %s" % quote(os.path.dirname(it.remote)))
        if code:
            raise Problem("cannot make its folder on the V1")
        code, out = v1.call(["push", it.local, part], long_time(it.size))
        if code:
            raise AdbError("push failed: %s" % show((out.strip().splitlines() or ["?"])[-1])[:120])
        _, out = v1.sh("sync; ls -ld %s" % quote(part), long_time(it.size))
        if ls_size(out) != it.size or v1.md5(part, it.size) != here:
            raise AdbError("the copy on the card is damaged")
        if not unchanged(it):
            raise Problem("still changing on the Mac")
        code, out = v1.change(
            "p=%s; [ ! -e \"$p\" ] || exit 8; touch \"$p.part\"; mv \"$p.part\" \"$p\" || exit 7; "
            "touch \"$p\"; sync; ls -ld \"$p\"" % quote(it.remote), long_time(it.size))
        if code == 8:
            raise Problem("a file with this name appeared on the V1; left alone", True)
        if code or ls_size(out) != it.size:
            raise AdbError("cannot give the finished copy its name")
        self.state.parts.remove(part)
        self.state.finish(it, here)
        return True

    def lost(self):
        if not self.v1.attached():
            raise Stop(NO_V1, "The V1 was unplugged. Plug it in and run again; "
                       "finished files are not copied twice.")

    def copy_or_problem(self, it):
        """copy() with one retry. Cleans up its own .part after a failure."""
        for last in (False, True):
            try:
                return self.copy(it)
            except (AdbError, Problem, OSError) as e:
                self.lost()
                try:
                    if it.remote + ".part" in self.state.parts:
                        self.drop_part(it.remote + ".part")
                except AdbError:
                    self.lost()
                if isinstance(e, Problem):
                    raise
                if isinstance(e, OSError):
                    raise Problem("cannot read it on the Mac: %s" % e.strerror)
                if last:
                    raise Problem(str(e))


# ---------------------------------------------------------------- commands

def listing(title, names, limit=8):
    if names:
        print(title)
        for n in names[:limit]:
            print("  " + show(n))
        if len(names) > limit:
            print("  ... and %d more" % (len(names) - limit))


def notify(text):
    """Text goes in as an argument, never as AppleScript source."""
    try:
        subprocess.run(["/usr/bin/osascript", "-e", "on run argv", "-e",
                        "display notification (item 1 of argv) with title \"V1 Drop\"",
                        "-e", "end run", text], timeout=10, stdin=subprocess.DEVNULL,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except (OSError, subprocess.SubprocessError):
        pass


def plan(args, state):
    scan = Scan(args.source)
    bad = name_problems(scan.items, state.done)
    todo = [it for it in scan.items if it.rel not in bad and
            (args.again or not state.is_done(it)) and
            not (args.auto and state.given_up(it))]
    return scan, bad, todo


def settle(todo):
    """Split into files that are ready and files that are still being written."""
    if todo:
        time.sleep(SETTLE)
    ready = [it for it in todo if unchanged(it)]
    return ready, [it.rel for it in todo if it not in ready]


def warnings(scan, bad, todo):
    listing("Not copied, the player cannot play these (convert to FLAC or MP3):", scan.unplayable)
    listing("Not copied, bad name (rename on the Mac):",
            ["%s: %s" % (r, why) for r, why in sorted(bad.items())])
    listing("Long names: the player may not open these from Folders:", name_warnings(todo))
    for n in scan.notes:
        print("Note: " + n)


def run_sync(args):
    os.makedirs(SUPPORT, exist_ok=True)
    with open(os.path.join(SUPPORT, "lock"), "a") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            raise Stop(BUSY, "Another v1drop is running.")
        return sync_locked(args)


def sync_locked(args):
    state = State()
    scan, bad, todo = plan(args, state)
    if not args.auto:
        warnings(scan, bad, todo)
    ready, moving = settle(todo)
    if not args.auto:
        listing("Still being written, left for next time:", scan.waiting + moving)
    if not args.again:
        # Same content with a new date: only the record changes.
        for it in list(ready):
            d = state.done.get(it.rel)
            if d and d["size"] == it.size:
                try:
                    same = md5_of(it.local) == d["md5"] and unchanged(it)
                except OSError:
                    continue
                if same:
                    state.finish(it, d["md5"])
                    ready.remove(it)
    if not ready:
        if not args.auto:
            print("Nothing new to copy.")
        return PROBLEMS if bad else OK

    v1 = V1(find_adb(args.adb), args.serial)
    if not v1.attached():
        raise Stop(NO_V1, "The V1 is not attached. %s waiting." % plural(len(ready)))
    copier = Copier(v1, state)
    copied = same = failed = row = size = 0
    stop = None
    try:
        v1.ready(DEST)
        if args.auto:
            print(time.strftime("--- %Y-%m-%d %H:%M:%S"))
        for part in list(state.parts):
            copier.drop_part(part)
        for n, it in enumerate(ready, 1):
            head = "[%d/%d] %s" % (n, len(ready), show(it.rel))
            began = time.time()
            try:
                if copier.copy_or_problem(it):
                    copied, size = copied + 1, size + it.size
                    print("%s  %s, %.1f s" % (head, mb(it.size), time.time() - began), flush=True)
                else:
                    same += 1
                    print("%s  already there" % head, flush=True)
                row = 0
            except Problem as e:
                failed += 1
                row = 0 if e.final else row + 1
                state.problem(it, str(e), e.final)
                print("%s  NOT COPIED: %s" % (head, e), flush=True)
                if row == 3:
                    raise Stop(PROBLEMS, "Three failures in a row, stopping.")
    except AdbError as e:
        stop = Stop(PROBLEMS if v1.attached() else NO_V1, "Stopped: %s." % e)
    except Stop as e:
        stop = e
    left = len(ready) - copied - same - failed
    if copied:
        print("Copied %s (%s)%s. They show under Folders > From Mac now, and in the library "
              "after the player's next start."
              % (plural(copied), mb(size), ", %d already there" % same if same else ""))
        notify("%s copied to the V1.%s" % (
            plural(copied), " %d not copied, run v1drop --status." % (failed + left)
            if failed + left else ""))
    if stop:
        raise Stop(stop.code, "%s%s" % (stop, " %s not copied yet." % plural(left) if left else ""))
    return PROBLEMS if failed or bad else OK


def run_dry(args):
    state = State()
    scan, bad, todo = plan(args, state)
    warnings(scan, bad, todo)
    ready, moving = settle(todo)
    listing("Still being written:", scan.waiting + moving)
    for it in ready:
        print("would copy %s  (%s)" % (show(it.remote[len(CARD) + 1:]), mb(it.size)))
    print("Dry run: %s, %s. The V1 was not asked what it already has."
          % (plural(len(ready)), mb(sum(it.size for it in ready))))
    return PROBLEMS if bad else OK


def run_status(args):
    state = State()
    scan, bad, todo = plan(args, state)
    print("Folder:    %s" % show(args.source))
    print("Finished:  %s" % plural(len(state.done)))
    print("Waiting:   %s, %s" % (plural(len(todo)), mb(sum(it.size for it in todo))))
    auto = os.path.exists(os.path.join(AGENTS, LABEL + ".plist"))
    print("Automatic: %s" % ("on" if auto else "off"))
    v1 = V1(find_adb(args.adb), args.serial)
    if not v1.attached():
        print("V1:        not attached")
    else:
        try:
            print("V1:        attached, %s free on the card" % mb(v1.ready(DEST).free))
        except (Stop, AdbError) as e:
            print("V1:        attached. %s" % e)
    warnings(scan, bad, [])
    here = {it.rel for it in scan.items}
    listing("Not copied last time:", ["%s: %s" % (r, p["reason"])
                                      for r, p in sorted(state.problems.items()) if r in here], 30)
    return OK


def launchctl(*args):
    return subprocess.run(("/bin/launchctl",) + args, stdin=subprocess.DEVNULL,
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode


def run_install(args):
    # macOS keeps LaunchAgents out of ~/Documents, so the agent runs a copy.
    # StartInterval, not a USB event: a USB event restarts the job every 10 s
    # for as long as the V1 stays plugged in.
    script = os.path.join(SUPPORT, "v1drop.py")
    plist = os.path.join(AGENTS, LABEL + ".plist")
    log = os.path.join(SUPPORT, "auto.log")
    adb = find_adb(args.adb)
    os.makedirs(SUPPORT, exist_ok=True)
    os.makedirs(AGENTS, exist_ok=True)
    if os.path.realpath(__file__) != os.path.realpath(script):
        shutil.copyfile(__file__, script)
    with open(plist, "wb") as f:
        plistlib.dump({
            "Label": LABEL,
            "ProgramArguments": ["/usr/bin/python3", script, "--auto", "--source", args.source,
                                 "--adb", adb, "--serial", args.serial],
            "StartInterval": INTERVAL,
            "RunAtLoad": True,
            "AbandonProcessGroup": True,    # leave a shared adb server running
            "StandardOutPath": log,
            "StandardErrorPath": log,
        }, f)
    domain = "gui/%d" % os.getuid()
    launchctl("bootout", domain + "/" + LABEL)
    for _ in range(5):                      # bootout finishes a little later
        if launchctl("bootstrap", domain, plist) == 0:
            break
        time.sleep(1)
    else:
        os.remove(plist)
        raise Stop(SETUP, "launchctl would not load %s" % plist)
    print("Automatic copying is on: %s is checked every %d s." % (show(args.source), INTERVAL))
    print("Log: %s" % log)
    for name in ("Documents", "Desktop", "Downloads"):
        if (args.source + "/").startswith(os.path.expanduser("~/%s/" % name)):
            print("Warning: macOS may not let automatic mode read ~/%s. Use ~/Music/V1." % name)
    if not os.path.isdir(args.source):
        print("Make the folder first: mkdir -p %s" % quote(args.source))
    return OK


def run_uninstall(args):
    launchctl("bootout", "gui/%d/%s" % (os.getuid(), LABEL))
    for path in (os.path.join(AGENTS, LABEL + ".plist"), os.path.join(SUPPORT, "v1drop.py")):
        if os.path.exists(path) and os.path.realpath(path) != os.path.realpath(__file__):
            os.remove(path)
    print("Automatic copying is off. The list of finished files stays in %s." % SUPPORT)
    return OK


def main(argv=None):
    ap = argparse.ArgumentParser(
        description="Copy new music from ~/Music/V1 to the TempoTec V1. Only adds files.",
        epilog="Exit codes: 0 done, 1 some files not copied, 2 setup problem, 3 V1 not attached, "
               "4 no usable card, 5 card full, 6 another run is active.")
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--dry-run", action="store_true", help="show what would be copied")
    mode.add_argument("--status", action="store_true", help="show counts, problems and the V1")
    mode.add_argument("--install", action="store_true", help="copy automatically when plugged in")
    mode.add_argument("--uninstall", action="store_true", help="stop copying automatically")
    mode.add_argument("--auto", action="store_true", help=argparse.SUPPRESS)
    ap.add_argument("--again", action="store_true",
                    help="compare every file with the V1 again; songs deleted there come back")
    ap.add_argument("--source", default=os.environ.get("V1DROP_SOURCE") or SOURCE,
                    help="folder to copy from (default ~/Music/V1, or $V1DROP_SOURCE)")
    ap.add_argument("--adb", help="path of adb")
    ap.add_argument("--serial", default=SERIAL, help="adb serial (default %(default)s)")
    args = ap.parse_args(argv)
    args.source = os.path.abspath(os.path.expanduser(args.source))
    for s in (sys.stdout, sys.stderr):
        if hasattr(s, "reconfigure"):
            s.reconfigure(encoding="utf-8", errors="replace")
    try:
        if args.install:
            return run_install(args)
        if args.uninstall:
            return run_uninstall(args)
        if args.auto:
            log = os.path.join(SUPPORT, "auto.log")
            if os.path.exists(log) and os.path.getsize(log) > LOG_MAX:
                os.truncate(log, 0)
        if not os.path.isdir(args.source):
            raise Stop(SETUP, "No folder %s. Make it with: mkdir -p %s"
                       % (show(args.source), quote(args.source)))
        if args.status:
            return run_status(args)
        return run_dry(args) if args.dry_run else run_sync(args)
    except Stop as e:
        # Automatic mode waits silently for the V1, the folder or another run.
        if not (args.auto and (e.code in (NO_V1, BUSY) or not os.path.isdir(args.source))):
            print(e, file=sys.stderr)
        return e.code
    except KeyboardInterrupt:
        print("\nStopped. Run again to go on.", file=sys.stderr)
        return 130


if __name__ == "__main__":
    sys.exit(main())
