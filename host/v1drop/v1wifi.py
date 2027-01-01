#!/usr/bin/python3
"""v1wifi: hands the v1drop folder to a paired V1 over Wi-Fi (docs/music-sync.md).

  v1wifi.py pair     once, with the V1 on the USB cable: gives it a secret key
  v1wifi.py serve    answers the V1 until Ctrl-C

The V1 asks (firmware/sync/v1-sync), this answers. Every request must carry an
HMAC made with the key, and the list goes back with one. The folder rules, the
names on the card and the list of finished files are v1drop's.
Python 3.9 standard library only.
"""
import argparse
import collections
import contextlib
import fcntl
import hashlib
import hmac
import http.server
import os
import re
import secrets
import socket
import socketserver
import sys
import tempfile
import threading
import time
import urllib.parse

import v1drop
from v1drop import Problem, State, Stop, mb, quote, show

if os.environ.get("V1DROP_SUPPORT"):            # tests and trials: other records
    v1drop.SUPPORT = os.environ["V1DROP_SUPPORT"]
PORT = 8098
V1_KEY = "/usr/data/player/sync.key"
RESULTS = {"ok": None, "have": None,
           "differs": ("a different file with this name is on the V1; left alone", True),
           "bad": ("it arrived damaged", False)}

Entry = collections.namedtuple("Entry", "item sha md5")


def key_path():
    return os.path.join(v1drop.SUPPORT, "wifi.key")


def load_key():
    try:
        with open(key_path()) as f:
            text = f.read().strip()
    except OSError:
        raise Stop(v1drop.SETUP, "Not paired. Plug in the V1 and run: v1wifi.py pair")
    if not re.fullmatch("[0-9a-f]{64}", text):
        raise Stop(v1drop.SETUP, "%s is damaged. Pair again." % key_path())
    return bytes.fromhex(text)


def mac_of(key, *parts):
    return hmac.new(key, "\n".join(parts).encode(), hashlib.sha256).hexdigest()


def home_address():
    """This Mac's address on the network. Connecting a UDP socket sends nothing."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.connect(("192.0.2.1", 9))
        return s.getsockname()[0]


@contextlib.contextmanager
def locked():
    """v1drop's own lock, so that USB and Wi-Fi never write the records together."""
    os.makedirs(v1drop.SUPPORT, exist_ok=True)
    with open(os.path.join(v1drop.SUPPORT, "lock"), "a") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            raise Stop(v1drop.BUSY, "v1drop is running")
        yield


class Library:
    """The files the V1 does not have yet."""
    def __init__(self, source):
        self.source = source
        self.guard = threading.Lock()
        self.hashes = {}            # file signature: (sha256, md5)
        self.entries = {}           # id: Entry, everything offered since the start

    def digest(self, it):
        if it.sig not in self.hashes:
            sha, md5 = hashlib.sha256(), hashlib.md5()
            with open(it.local, "rb") as f:
                for block in iter(lambda: f.read(1 << 20), b""):
                    sha.update(block)
                    md5.update(block)
            self.hashes[it.sig] = sha.hexdigest(), md5.hexdigest()
        return self.hashes[it.sig]

    def listing(self):
        with self.guard, locked():
            state = State()
            _, _, todo = v1drop.plan(argparse.Namespace(source=self.source, again=False, auto=True),
                                     state)
            ready, _ = v1drop.settle(todo)
            lines = []
            for it in ready:
                try:
                    sha, md5 = self.digest(it)
                except OSError:
                    continue
                if not v1drop.unchanged(it):
                    continue
                d = state.done.get(it.rel)
                if d and d["size"] == it.size and d["md5"] == md5:
                    state.finish(it, md5)       # same content with a new date
                    continue
                path = it.remote[len(v1drop.DEST) + 1:]
                name = hashlib.sha256((path + "\n" + sha).encode("utf-8", "replace")).hexdigest()[:32]
                self.entries[name] = Entry(it, sha, md5)
                lines.append("%s %s %d %s\n" % (name, sha, it.size, path))
            return "".join(lines)

    def report(self, name, result):
        e = self.entries[name]
        with self.guard, locked():
            state = State()
            if RESULTS[result]:
                state.problem(e.item, *RESULTS[result])
            else:
                state.finish(e.item, e.md5)
        return e


class Handler(http.server.BaseHTTPRequestHandler):
    timeout = 30
    server_version, sys_version = "v1wifi", ""

    def log_message(self, *args):
        pass

    def answer(self, code, body=b""):
        self.send_response(code)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def allowed(self, what, query):
        """The HMAC covers what is asked and a number that works only once."""
        srv, nonce, given = self.server, query.get("n", ""), query.get("a", "")
        if not re.fullmatch("[0-9a-f]{32}", nonce) or not re.fullmatch("[0-9a-f]{64}", given):
            return False
        if not hmac.compare_digest(mac_of(srv.key, "ask", what, nonce), given):
            return False
        with srv.guard:
            if nonce in srv.used:
                return False
            srv.used.add(nonce)
        return True

    def do_GET(self):
        url = urllib.parse.urlsplit(self.path)
        query = dict(urllib.parse.parse_qsl(url.query))
        if not self.allowed(url.path, query):
            return self.answer(403)
        lib, parts = self.server.library, url.path.split("/")[1:]
        if parts == ["alive"]:
            return self.answer(200)
        try:
            if parts == ["list"]:
                body = lib.listing()
                sign = mac_of(self.server.key, "list", query["n"], body)
                print("%s  list: %s" % (time.strftime("%H:%M:%S"),
                                        v1drop.plural(body.count("\n"))), flush=True)
                return self.answer(200, (sign + "\n" + body).encode())
            if len(parts) == 2 and parts[0] == "file" and parts[1] in lib.entries:
                return self.send_file(lib.entries[parts[1]])
            if len(parts) == 3 and parts[0] == "done" and parts[1] in lib.entries and \
                    parts[2] in RESULTS:
                e = lib.report(parts[1], parts[2])
                print("%s  %s: %s" % (time.strftime("%H:%M:%S"), parts[2], show(e.item.rel)),
                      flush=True)
                return self.answer(200)
        except Stop as e:
            print("%s  %s" % (time.strftime("%H:%M:%S"), e), flush=True)
            return self.answer(503)
        self.answer(404)

    def send_file(self, e):
        size, start = e.item.size, 0
        m = re.fullmatch(r"bytes=(\d{1,15})-", self.headers.get("Range", ""))
        if m:
            start = int(m.group(1))
        try:
            f = open(e.item.local, "rb")
        except OSError:
            return self.answer(410)
        with f:
            if not v1drop.unchanged(e.item):
                return self.answer(410)         # changed since the list was made
            if start >= size:
                return self.answer(416)
            self.send_response(206 if m else 200)
            if m:
                self.send_header("Content-Range", "bytes %d-%d/%d" % (start, size - 1, size))
            self.send_header("Content-Length", str(size - start))
            self.send_header("Connection", "close")
            self.end_headers()
            f.seek(start)
            left = size - start
            try:
                while left:
                    block = f.read(min(1 << 16, left))
                    if not block:
                        break
                    self.wfile.write(block)
                    left -= len(block)
            except OSError:
                pass                            # the V1 went away; it asks again
        self.close_connection = True


class Server(http.server.ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, where, key, source):
        self.key, self.library = key, Library(source)
        self.used, self.guard = set(), threading.Lock()
        super().__init__(where, Handler)

    def server_bind(self):          # without HTTPServer's slow look-up of our own name
        socketserver.TCPServer.server_bind(self)
        self.server_name, self.server_port = self.server_address[:2]


def run_serve(args):
    key = load_key()
    v1drop.Scan(args.source)                    # says so now if the folder is missing
    srv = Server((args.bind or home_address(), args.port), key, args.source)
    print("Serving %s on %s:%d. Ctrl-C stops." % ((show(args.source),) + srv.server_address),
          flush=True)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
    return v1drop.OK


def run_pair(args):
    """The key goes over the cable. Whoever holds the cable is the owner."""
    v1 = v1drop.V1(v1drop.find_adb(args.adb), args.serial)
    if not v1.attached():
        raise Stop(v1drop.NO_V1, "The V1 is not attached. Pairing needs the USB cable.")
    os.makedirs(v1drop.SUPPORT, exist_ok=True)
    try:
        key = load_key().hex()                  # pairing again keeps the key
    except Stop:
        key = secrets.token_hex(32)
    where = "%s:%d" % (args.bind or home_address(), args.port)
    host = socket.gethostname().split(".")[0] + ".local"
    fd, tmp = tempfile.mkstemp(dir=v1drop.SUPPORT)      # mkstemp: owner only
    try:
        with os.fdopen(fd, "w") as f:
            f.write("%s\n%s\n%s\n" % (key, where, host))
        code, _ = v1.call(["push", tmp, V1_KEY + ".new"], v1drop.SHORT)
        if code:
            raise Problem("cannot write the key to the V1")
        code, _ = v1.sh("chmod 600 %s && mv %s %s && sync" % (
            quote(V1_KEY + ".new"), quote(V1_KEY + ".new"), quote(V1_KEY)))
        if code:
            raise Problem("cannot store the key on the V1")
        with open(tmp, "w") as f:
            f.write(key + "\n")
        os.replace(tmp, key_path())
    finally:
        with contextlib.suppress(FileNotFoundError):
            os.remove(tmp)
    print("Paired. The V1 will look for this Mac at %s." % where)
    return v1drop.OK


def main(argv=None):
    p = argparse.ArgumentParser(description="Hands new music to a paired V1 over Wi-Fi.")
    p.add_argument("command", choices=["pair", "serve"])
    p.add_argument("--source", default=os.environ.get("V1DROP_SOURCE") or v1drop.SOURCE)
    p.add_argument("--bind", help="this Mac's address (default: found by itself)")
    p.add_argument("--port", type=int, default=PORT)
    p.add_argument("--adb")
    p.add_argument("--serial", default=v1drop.SERIAL)
    args = p.parse_args(argv)
    args.source = os.path.abspath(os.path.expanduser(args.source))
    try:
        return {"pair": run_pair, "serve": run_serve}[args.command](args)
    except (Stop, Problem, v1drop.AdbError) as e:
        print(e, file=sys.stderr)
        return getattr(e, "code", v1drop.PROBLEMS)


if __name__ == "__main__":
    sys.exit(main())
