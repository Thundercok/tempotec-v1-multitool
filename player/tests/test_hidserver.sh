#!/bin/sh
# tests/hidserver_host on 127.0.0.1 with a plain file as the HID device:
# a client that never sends AUTH is dropped after --auth-sec, even while it
# keeps sending blank lines; a client that authenticates stays.
#   sh tests/test_hidserver.sh   (from player/, after make tests/hidserver_host)
here=$(cd "$(dirname "$0")" && pwd)
srv=$here/hidserver_host
T=$(mktemp -d)
trap 'kill "$pid" 2>/dev/null; rm -rf "$T"' EXIT
: > "$T/hidg"
port=$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1])')
"$srv" --bind 127.0.0.1 --port "$port" --dev "$T/hidg" --token sekrit --auth-sec 2 --idle 30 2>"$T/log" &
pid=$!
python3 - "$port" <<'PY'
import socket, sys, time
port = int(sys.argv[1])
for _ in range(50):
    try:
        socket.create_connection(("127.0.0.1", port), 1).close()
        break
    except OSError:
        time.sleep(0.1)
fails = 0
def check(name, ok):
    global fails
    print(("PASS " if ok else "FAIL ") + name)
    fails += not ok
def drain(s):
    try:
        while s.recv(4096):
            pass
        return True                      # closed by the server
    except (socket.timeout, BlockingIOError):
        return False
    except OSError:
        return True
# 1: blank lines every 0.5 s, never AUTH: dropped within ~2 s
s = socket.create_connection(("127.0.0.1", port), 2)
s.settimeout(0.4)
t0, closed = time.time(), False
while time.time() - t0 < 6 and not closed:
    try:
        s.sendall(b"\n")
    except OSError:
        closed = True
        break
    closed = drain(s)
    time.sleep(0.1)
check("a client sending only blank lines is dropped (%.1f s)" % (time.time() - t0),
      closed and time.time() - t0 < 4.5)
s.close()
# 2: authenticated client is not dropped at the auth deadline
s = socket.create_connection(("127.0.0.1", port), 2)
s.settimeout(0.5)
s.sendall(b"AUTH sekrit\n")
time.sleep(0.5)
s.recv(4096)
t0, closed = time.time(), False
while time.time() - t0 < 3.5:
    s.sendall(b"\n")
    closed = drain(s)
    if closed:
        break
    time.sleep(0.3)
check("an authenticated client stays past the deadline", not closed)
s.close()
print("hidserver: %d failed" % fails)
sys.exit(1 if fails else 0)
PY
