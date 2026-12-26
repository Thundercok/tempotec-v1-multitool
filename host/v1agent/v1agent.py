#!/usr/bin/env python3
"""Universal host posture & recon agent for the TempoTec V1 (macOS, Linux, Windows).

Zero third-party dependencies. Speaks the line protocol in docs/breach.md over
--stdio or `adb shell` to the V1's /tmp/v1mac.{in,out} FIFOs.
"""
import argparse
import os
import platform
import random
import re
import shutil
import subprocess
import sys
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


def tcp_listeners():
    """Return (exposed_ports, local_ports) as sets of ints."""
    sysname = platform.system()
    exposed, local = set(), set()
    if sysname == "Linux":
        for path in ("/proc/net/tcp", "/proc/net/tcp6"):
            try:
                with open(path, "r", encoding="utf-8", errors="ignore") as f:
                    for line in f.readlines()[1:]:
                        parts = line.split()
                        if len(parts) < 4 or parts[3] != "0A":  # TCP_LISTEN
                            continue
                        ip_hex, port_hex = parts[1].split(":")
                        port = int(port_hex, 16)
                        if path.endswith("tcp"):
                            is_loop = ip_hex.endswith("7F")
                        else:
                            is_loop = ip_hex == "00000000000000000000000001000000"
                        (local if is_loop else exposed).add(port)
            except Exception:
                pass
    elif sysname == "Darwin":
        out = run(["lsof", "-nP", "-iTCP", "-sTCP:LISTEN"], timeout=4)
        for line in out.splitlines()[1:]:
            parts = line.split()
            if len(parts) < 9:
                continue
            addr = parts[8]
            m = re.search(r":(\d+)$", addr)
            if not m:
                continue
            port = int(m.group(1))
            is_loop = addr.startswith("127.") or addr.startswith("[::1]") or addr.startswith("localhost:")
            (local if is_loop else exposed).add(port)
    elif sysname == "Windows":
        out = run(["netstat", "-ano", "-p", "TCP"], timeout=4)
        for line in out.splitlines():
            parts = line.split()
            if len(parts) < 4 or parts[3].upper() != "LISTENING":
                continue
            addr = parts[1]
            m = re.search(r":(\d+)$", addr)
            if not m:
                continue
            port = int(m.group(1))
            is_loop = addr.startswith("127.") or addr.startswith("[::1]")
            (local if is_loop else exposed).add(port)
    return exposed, local


def posture(exposed, local):
    sysname = platform.system()
    all_ports = exposed | local
    fw = enc = integrity = mic = cam = "unknown"
    ssh = "on" if 22 in all_ports else "off"
    screen = "on" if (5900 in all_ports or 3389 in all_ports) else "off"

    if sysname == "Darwin":
        s = run(["/usr/libexec/ApplicationFirewall/socketfilterfw", "--getglobalstate"]).lower()
        if "enabled" in s:
            fw = "on"
        elif "disabled" in s:
            fw = "off"
        s = run(["/usr/bin/fdesetup", "status"]).lower()
        if "filevault is on" in s:
            enc = "on"
        elif "filevault is off" in s:
            enc = "off"
        s = run(["/usr/bin/csrutil", "status"]).lower()
        if "enabled" in s:
            integrity = "on"
        elif "disabled" in s:
            integrity = "off"
    elif sysname == "Linux":
        if shutil.which("ufw"):
            s = run(["ufw", "status"]).lower()
            if "status: active" in s:
                fw = "on"
            elif "status: inactive" in s:
                fw = "off"
        if shutil.which("lsblk"):
            s = run(["lsblk", "-o", "TYPE"])
            enc = "on" if "crypt" in s else "off"
        try:
            efidir = "/sys/firmware/efi/efivars"
            sb = [n for n in os.listdir(efidir) if n.startswith("SecureBoot-")]
            if sb:
                with open(os.path.join(efidir, sb[0]), "rb") as f:
                    data = f.read()
                if len(data) >= 5:
                    integrity = "on" if data[4] == 1 else "off"
        except Exception:
            pass
        # Live mic capture state via ALSA procfs
        mic = "off"
        try:
            import glob
            for st in glob.glob("/proc/asound/card*/pcm*c/sub*/status"):
                with open(st, "r", encoding="utf-8", errors="ignore") as f:
                    if "state: RUNNING" in f.read():
                        mic = "on"
                        break
        except Exception:
            mic = "unknown"
        # Live camera state via open /dev/video* descriptors
        cam = "off"
        try:
            import glob
            devs = glob.glob("/dev/video*")
            if devs and shutil.which("fuser"):
                r = subprocess.run(["fuser"] + devs, capture_output=True, text=True, timeout=2)
                cam = "on" if r.returncode == 0 and r.stdout.strip() else "off"
            elif not devs:
                cam = "unknown"
        except Exception:
            cam = "unknown"
    elif sysname == "Windows":
        s = run(["netsh", "advfirewall", "show", "allprofiles", "state"]).lower()
        if "state" in s:
            fw = "on" if " on" in s else "off"
        s = run(["manage-bde", "-status"]).lower()
        if "protection on" in s:
            enc = "on"
        elif "protection off" in s:
            enc = "off"
        s = run(["powershell", "-NoProfile", "-Command", "Confirm-SecureBootUEFI"]).lower()
        if s == "true":
            integrity = "on"
        elif s == "false":
            integrity = "off"

    return {
        "firewall": fw,
        "encrypt": enc,
        "integrity": integrity,
        "ssh": ssh,
        "screen": screen,
        "mic": mic,
        "cam": cam,
        "exposed": str(len(exposed)),
        "local": str(len(local)),
    }


def gather_facts():
    os_s, chip, model = detect_os_chip()
    exposed, local = tcp_listeners()
    facts = {
        "os": os_s,
        "chip": chip,
        "disk": str(int(shutil.disk_usage(os.path.abspath(os.sep)).used * 100 / max(1, shutil.disk_usage(os.path.abspath(os.sep)).total))),
    }
    facts.update(posture(exposed, local))
    return model, facts, exposed, local


def emit_snapshot(write, seed):
    model, facts, exposed, local = gather_facts()
    write(f"hello 1 {seed} {model}")
    write("gate open")
    for k, v in facts.items():
        if v:
            write(f"fact {k} {clean(v)}")
    nodes = [("port", p, f"exposed:{p}") for p in sorted(exposed)[:7]]
    nodes += [("port", p, f"local:{p}") for p in sorted(local)[: max(0, 12 - len(nodes))]]
    if nodes:
        write(f"nodes {len(nodes)}")
        for kind, port, name in nodes:
            write(f"node {kind} {port} {clean(name, 23)}")


def main():
    ap = argparse.ArgumentParser(description="Universal host posture agent for TempoTec V1")
    ap.add_argument("--once", action="store_true", help="Print one posture snapshot and exit")
    ap.add_argument("--stdio", action="store_true", help="Speak line protocol on stdin/stdout")
    ap.add_argument("--adb", default="adb", help="Path to adb binary")
    ap.add_argument("--serial", default=None, help="ADB device serial")
    args = ap.parse_args()

    seed = random.randint(1, 2**31 - 1)
    if args.once:
        emit_snapshot(lambda line: print(line, flush=True), seed)
        return 0

    if args.stdio:
        emit_snapshot(lambda line: print(line, flush=True), seed)
        last = time.monotonic()
        try:
            while True:
                if time.monotonic() - last >= 2.0:
                    print("alive", flush=True)
                    last = time.monotonic()
                time.sleep(0.5)
        except KeyboardInterrupt:
            return 0

    # ADB bridge mode (connects to V1's /tmp/v1mac.{in,out} FIFOs)
    cmd = [args.adb]
    if args.serial:
        cmd += ["-s", args.serial]
    script = (
        "stty -echo 2>/dev/null; I=/tmp/v1mac.in; O=/tmp/v1mac.out; "
        "if [ -p $I ] && [ -p $O ]; then cat <>$O & C=$!; trap 'kill $C 2>/dev/null' EXIT; cat >$I; fi"
    )
    cmd += ["shell", script]
    print(f"Connecting via {' '.join(cmd[:3])} (Ctrl-C to stop)...", file=sys.stderr)
    try:
        while True:
            proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
            try:
                def send(line):
                    if proc.stdin and proc.poll() is None:
                        proc.stdin.write(line + "\n")
                        proc.stdin.flush()
                emit_snapshot(send, seed)
                while proc.poll() is None:
                    time.sleep(2.0)
                    send("alive")
            except (BrokenPipeError, OSError):
                pass
            finally:
                try:
                    proc.terminate()
                    proc.wait(timeout=1)
                except Exception:
                    pass
            time.sleep(2.0)
    except KeyboardInterrupt:
        return 0


if __name__ == "__main__":
    sys.exit(main())
