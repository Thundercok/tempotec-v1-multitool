#!/usr/bin/env python3
"""Universal host posture & recon agent for the TempoTec V1 (macOS, Linux, Windows).

Zero third-party dependencies. Speaks the line protocol in docs/breach.md over
--stdio or `adb shell` to the V1's /tmp/v1mac.{in,out} FIFOs.
"""
import argparse
import glob
import os
import platform
import queue
import random
import re
import shutil
import subprocess
import sys
import threading
import time


def run(cmd, timeout=3):
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout)
        return (r.stdout or "").strip()
    except Exception:
        return ""


def clean(val, max_bytes=46):
    s = re.sub(r"[\x00-\x1f\\]+", " ", str(val)).strip()
    s = re.sub(r"\s+", " ", s)
    return s.encode("utf-8")[:max_bytes].decode("utf-8", errors="ignore")


def detect_os_chip():
    sysname = platform.system()
    if sysname == "Darwin":
        ver = platform.mac_ver()[0] or platform.release()
        os_s = f"macOS {ver}"
        chip = run(["sysctl", "-n", "machdep.cpu.brand_string"]) or platform.machine()
        model = run(["sysctl", "-n", "hw.model"]) or "Mac"
    elif sysname == "Linux":
        os_s = f"Linux {platform.release()}"
        try:
            with open("/etc/os-release", "r", encoding="utf-8", errors="ignore") as f:
                for line in f:
                    if line.startswith("PRETTY_NAME="):
                        os_s = line.split("=", 1)[1].strip().strip('"')
                        break
        except Exception:
            pass
        chip = platform.machine()
        try:
            with open("/proc/cpuinfo", "r", encoding="utf-8", errors="ignore") as f:
                for line in f:
                    if line.startswith("model name"):
                        chip = line.split(":", 1)[1].strip()
                        break
        except Exception:
            pass
        model = "Linux PC"
    elif sysname == "Windows":
        os_s = f"Windows {platform.release()}"
        chip = platform.processor() or platform.machine()
        model = "Windows PC"
    else:
        os_s = sysname
        chip = platform.machine()
        model = sysname or "Host"
    return clean(os_s), clean(chip), clean(model, 30)


def is_loopback(host):
    h = host.strip("[]").lower()
    return h.startswith("127.") or h == "::1" or h.startswith("::ffff:127.") or h.endswith("%lo0") or h == "localhost"


def split_ports(pairs):
    """[(is_loopback, port)] -> (exposed, local). A port open both ways is exposed."""
    exposed = {p for loop, p in pairs if not loop}
    return exposed, {p for loop, p in pairs if loop} - exposed


def parse_netstat_bsd(text):
    """`netstat -anW -p tcp` of macOS: every listener, also those of the system,
    which lsof hides from a normal user."""
    pairs = []
    for line in text.splitlines():
        w = line.split()
        if len(w) >= 6 and w[0].startswith("tcp") and w[5] == "LISTEN":
            host, _, port = w[3].rpartition(".")
            if port.isdigit():
                pairs.append((is_loopback(host), int(port)))
    return split_ports(pairs)


def parse_netstat_windows(text):
    """`netstat -ano`. The state is a translated word, so a listener is known by
    its far end, which is port 0."""
    pairs = []
    for line in text.splitlines():
        w = line.split()
        if len(w) >= 4 and w[0].upper() == "TCP" and w[2] in ("0.0.0.0:0", "[::]:0"):
            host, _, port = w[1].rpartition(":")
            if port.isdigit():
                pairs.append((is_loopback(host), int(port)))
    return split_ports(pairs)


def parse_proc_tcp(text):
    """/proc/net/tcp and tcp6, one after the other."""
    pairs = []
    for line in text.splitlines():
        w = line.split()
        if len(w) < 4 or w[3] != "0A" or ":" not in w[1]:       # 0A: listening
            continue
        ip, port = w[1].split(":")
        if len(ip) == 8:
            loop = ip.endswith("7F")
        else:
            loop = ip == "00000000000000000000000001000000" or (ip.startswith("0000000000000000FFFF0000") and ip.endswith("7F"))
        pairs.append((loop, int(port, 16)))
    return split_ports(pairs)


def tcp_listeners():
    """(exposed ports, local ports), or None when this computer does not tell."""
    sysname = platform.system()
    if sysname == "Linux":
        text = ""
        for path in ("/proc/net/tcp", "/proc/net/tcp6"):
            try:
                with open(path, "r", encoding="utf-8", errors="ignore") as f:
                    text += f.read() + "\n"
            except OSError:
                pass
        return parse_proc_tcp(text) if text else None
    if sysname == "Darwin":
        text = run(["/usr/sbin/netstat", "-anW", "-p", "tcp"], timeout=4)
        return parse_netstat_bsd(text) if text else None
    if sysname == "Windows":
        text = run(["netstat", "-ano"], timeout=4)
        return parse_netstat_windows(text) if text else None
    return None


def port_facts(ports):
    if ports is None:                        # not known is not the same as closed
        return {"ssh": "unknown", "screen": "unknown"}
    exposed, local = ports
    both = exposed | local
    return {
        "ssh": "on" if 22 in both else "off",
        "screen": "on" if both & {5900, 3389} else "off",
        "exposed": str(len(exposed)),
        "local": str(len(local)),
    }


def parse_windows_firewall(text):
    """On only when it is on for every kind of network."""
    states = re.findall(r"^\s*state\s+(on|off)\s*$", text, re.I | re.M)
    if not states:
        return "unknown"
    return "off" if any(s.lower() == "off" for s in states) else "on"


def protection():
    """Firewall, disk encryption, system integrity. Slow: these start programs."""
    sysname = platform.system()
    fw = enc = integrity = "unknown"
    if sysname == "Darwin":
        s = run(["/usr/libexec/ApplicationFirewall/socketfilterfw", "--getglobalstate"]).lower()
        fw = "on" if "enabled" in s else "off" if "disabled" in s else fw
        s = run(["/usr/bin/fdesetup", "status"]).lower()
        enc = "on" if "filevault is on" in s else "off" if "filevault is off" in s else enc
        s = run(["/usr/bin/csrutil", "status"]).lower()
        integrity = "on" if "enabled" in s else "off" if "disabled" in s else integrity
    elif sysname == "Linux":
        if shutil.which("ufw"):
            s = run(["ufw", "status"]).lower()
            fw = "on" if "status: active" in s else "off" if "status: inactive" in s else fw
        if shutil.which("lsblk"):
            s = run(["lsblk", "-o", "TYPE"])
            enc = "on" if "crypt" in s else "off" if s else enc
        try:
            efidir = "/sys/firmware/efi/efivars"
            sb = [n for n in os.listdir(efidir) if n.startswith("SecureBoot-")]
            if sb:
                with open(os.path.join(efidir, sb[0]), "rb") as f:
                    data = f.read()
                if len(data) >= 5:
                    integrity = "on" if data[4] == 1 else "off"
        except OSError:
            pass
    elif sysname == "Windows":
        fw = parse_windows_firewall(run(["netsh", "advfirewall", "show", "allprofiles", "state"]))
        s = run(["manage-bde", "-status"]).lower()
        enc = "on" if "protection on" in s else "off" if "protection off" in s else enc
        s = run(["powershell", "-NoProfile", "-Command", "Confirm-SecureBootUEFI"]).lower()
        integrity = "on" if s == "true" else "off" if s == "false" else integrity
    return {"firewall": fw, "encrypt": enc, "integrity": integrity}


def senses():
    """Whether the microphone and the camera are in use now. Linux only."""
    mic = cam = "unknown"
    if platform.system() != "Linux":
        return {"mic": mic, "cam": cam}
    states = glob.glob("/proc/asound/card*/pcm*c/sub*/status")
    if states:
        mic = "off"
        for path in states:
            try:
                with open(path, "r", encoding="utf-8", errors="ignore") as f:
                    if "state: RUNNING" in f.read():
                        mic = "on"
            except OSError:
                pass
    devs = glob.glob("/dev/video*")
    if devs and shutil.which("fuser"):
        cam = "on" if run(["fuser"] + devs, timeout=2) else "off"
    return {"mic": mic, "cam": cam}


class Watch:
    """What this computer is like now. look() may take seconds."""
    PROTECTION_EVERY = 30

    def __init__(self):
        self.os, self.chip, self.model = detect_os_chip()
        self._protection, self._at = {}, None

    def look(self):
        """(facts, nodes)"""
        now = time.monotonic()
        if self._at is None or now - self._at >= self.PROTECTION_EVERY:
            self._protection, self._at = protection(), now
        disk = shutil.disk_usage(os.path.abspath(os.sep))
        facts = {"os": self.os, "chip": self.chip, "disk": str(disk.used * 100 // max(1, disk.total))}
        ports = tcp_listeners()
        facts.update(self._protection)
        facts.update(port_facts(ports))
        facts.update(senses())
        exposed, local = ports or (set(), set())
        nodes = [("port", p, f"exposed:{p}") for p in sorted(exposed)[:7]]
        nodes += [("port", p, f"local:{p}") for p in sorted(local)[: 12 - len(nodes)]]
        return facts, nodes


class Talk:
    """One conversation with the V1: docs/breach.md. Never waits."""

    def __init__(self, write, model):
        self.write, self.model = write, model
        self.facts, self.nodes = {}, []      # the newest known
        self.said, self.said_nodes = {}, []
        self.spoke = 0.0

    def say(self, line, now):
        self.write(line)
        self.spoke = now

    def hello(self, now):
        """The V1 forgets everything at a hello."""
        self.say(f"hello 1 {random.randint(1, 2**32 - 1)} {self.model}", now)
        self.say("gate open", now)
        self.said, self.said_nodes = {}, []
        self.news(now)

    def news(self, now):
        for k, v in self.facts.items():
            if v and self.said.get(k) != v:
                self.said[k] = v
                self.say(f"fact {k} {clean(v)}", now)
        if self.nodes and self.nodes != self.said_nodes:
            self.said_nodes = self.nodes
            self.say(f"nodes {len(self.nodes)}", now)
            for kind, port, name in self.nodes:
                self.say(f"node {kind} {port} {clean(name, 23)}", now)

    def heard(self, line, now):
        w = line.split()
        if w[:1] == ["hi"]:
            self.hello(now)
        elif w[:1] == ["do"] and len(w) > 1 and re.fullmatch(r"[a-z0-9]{1,12}", w[1]):
            self.say(f"did {w[1]} no Not possible on this computer", now)
        elif w[:2] == ["show", "start"]:
            self.say("show off", now)

    def tick(self, now):
        if now - self.spoke >= 2.0:
            self.say("alive", now)


READY, LEFT = "v1breach-ready", "v1breach-left"
LOOK_EVERY = 5


def read_lines(stream, inbox):
    for raw in iter(stream.readline, b""):
        inbox.put(raw.decode("utf-8", errors="replace").strip())
    inbox.put(None)


def talk(stream, write, watch, marked):
    """Until the other side is gone. `marked`: it begins after the ready word."""
    inbox, looks, over = queue.Queue(), queue.Queue(), threading.Event()

    def look():
        while not over.is_set():
            try:
                looks.put(watch.look())
            except Exception as e:
                print(f"v1agent: {e}", file=sys.stderr)
            over.wait(LOOK_EVERY)

    threading.Thread(target=read_lines, args=(stream, inbox), daemon=True).start()
    threading.Thread(target=look, daemon=True).start()
    t = Talk(write, watch.model)
    ready = not marked
    if ready:
        t.hello(time.monotonic())
    try:
        while True:
            try:
                line = inbox.get(timeout=0.25)
            except queue.Empty:
                line = ""
            now = time.monotonic()
            if line is None or (ready and line.endswith(LEFT)):
                return
            while not looks.empty():
                t.facts, t.nodes = looks.get()
            if not ready:
                if line.endswith(READY):     # a prompt may be in front of it
                    ready = True
                    t.hello(now)
                continue
            if line:
                t.heard(line, now)
            t.news(now)
            t.tick(now)
    finally:
        over.set()


# What runs on the V1. The same as ADBLink.script in host/v1breach, where it is explained.
SCRIPT = (
    "stty -echo 2>/dev/null; PS1=; M=v1breach; I=/tmp/v1mac.in; O=/tmp/v1mac.out; "
    "if [ -p $I ] && [ -p $O ]; then N=$(ls -i $I $O 2>/dev/null); exec 3<&0; echo $M-ready; "
    "cat <>$O & C=$!; while read -r l; do echo \"$l\"; done <&3 >$I & W=$!; "
    "trap 'kill $C $W 2>/dev/null; exit 0' 1 2 15; "
    "while [ -p $I ] && [ \"$(ls -i $I $O 2>/dev/null)\" = \"$N\" ] && kill -0 $C 2>/dev/null && kill -0 $W 2>/dev/null; "
    "do sleep 1 & wait $!; done; "
    "[ \"$(ls -i $I $O 2>/dev/null)\" = \"$N\" ] || echo $M-left; kill $C $W 2>/dev/null; fi; exit 0"
)


def writer(stream):
    def write(line):
        stream.write((line + "\n").encode("utf-8"))
        stream.flush()
    return write


def main():
    ap = argparse.ArgumentParser(description="Universal host posture agent for TempoTec V1")
    ap.add_argument("--once", action="store_true", help="Print one posture snapshot and exit")
    ap.add_argument("--stdio", action="store_true", help="Speak line protocol on stdin/stdout")
    ap.add_argument("--adb", default="adb", help="Path to adb binary")
    ap.add_argument("--serial", default=None, help="ADB device serial")
    args = ap.parse_args()

    watch = Watch()
    if args.once:
        t = Talk(lambda line: print(line, flush=True), watch.model)
        t.facts, t.nodes = watch.look()
        t.hello(time.monotonic())
        return 0

    try:
        if args.stdio:
            talk(sys.stdin.buffer, writer(sys.stdout.buffer), watch, marked=False)
            return 0
        cmd = [args.adb] + (["-s", args.serial] if args.serial else []) + ["shell", SCRIPT]
        print(f"Connecting via {args.adb} (Ctrl-C to stop)...", file=sys.stderr)
        while True:
            proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
            try:
                talk(proc.stdout, writer(proc.stdin), watch, marked=True)
            except OSError:                  # it went away while we spoke
                pass
            finally:
                proc.terminate()
                try:
                    proc.wait(timeout=1)
                except subprocess.TimeoutExpired:
                    proc.kill()
            time.sleep(2.0)
    except KeyboardInterrupt:
        return 0


if __name__ == "__main__":
    sys.exit(main())
