#!/usr/bin/env python3
"""Push tiered laptop diagnostics to the TempoTec V1 over ADB.

Invasiveness levels (--level):
    passive   No sudo, minimal exposure: OS, uptime, load, RAM, disk, battery,
              USB device list, and primary IP.
    standard  (default) No sudo: adds Wi-Fi, gateway, DNS, listening ports,
              thermal limit, and top CPU/RAM processes.
    deep      Opt-in: adds security posture (SIP, FileVault, Gatekeeper,
              firewall), persistence item counts, active outbound sockets,
              hardware serial (if readable), and recent error log counts.
              Never blocks on password prompts (sudo -n only where optional).

Privacy switches:
    --only CAT[,CAT...]  Select categories from: sys,pwr,net,usb,proc,sec
    --redact             Mask hostname, serial, Wi-Fi SSID, IPs, and args.

Usage:
    python3 tools/v1_laptop_diag.py                     # watch (standard)
    python3 tools/v1_laptop_diag.py --level passive     # minimal footprint
    python3 tools/v1_laptop_diag.py --level deep        # include security/logs
    python3 tools/v1_laptop_diag.py --only pwr,usb      # pick categories
    python3 tools/v1_laptop_diag.py --redact --print    # preview redacted output
    python3 tools/v1_laptop_diag.py --once              # push once and exit
"""

import argparse
import os
import platform
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from datetime import datetime


REMOTE_PATH = "/tmp/v1_laptop_diag.txt"
DEFAULT_SERIAL = "ingenic_2233"
ALL_CATS = ("sys", "pwr", "net", "usb", "proc", "sec")
LEVEL_CATS = {
    "passive": ("sys", "pwr", "usb"),
    "standard": ("sys", "pwr", "net", "usb", "proc"),
    "deep": ("sys", "pwr", "net", "usb", "proc", "sec"),
}


def _clean(val, max_len=70):
    s = str(val or "").replace("\r", " ").replace("\n", " ").replace("|", "/")
    s = re.sub(r"\s+", " ", s).strip()
    return s[:max_len] if len(s) > max_len else s


def _run(cmd, timeout=5):
    try:
        res = subprocess.run(
            cmd,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            timeout=timeout,
            check=False,
        )
        return res.stdout.strip() if res.returncode == 0 else ""
    except (OSError, subprocess.SubprocessError):
        return ""


def _run_any(cmd, timeout=5):
    """Like _run but returns combined stdout even on non-zero exit (e.g. spctl)."""
    try:
        res = subprocess.run(
            cmd,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=timeout,
            check=False,
        )
        return res.stdout.strip()
    except (OSError, subprocess.SubprocessError):
        return ""


def _mask_ip(ip, redact):
    if not redact or not ip:
        return ip
    if ":" in ip:
        return "[ip6]"
    parts = ip.split(".")
    if len(parts) == 4:
        return f"{parts[0]}.{parts[1]}.x.x"
    return "[redacted]"


def _read_text(path):
    try:
        with open(path, "r", encoding="utf-8", errors="ignore") as f:
            return f.read().strip()
    except OSError:
        return ""


def _fmt_bytes_gb(n):
    return f"{n / (1024 ** 3):.1f}G"


def _fmt_uptime(secs):
    secs = max(0, int(secs))
    days, rem = divmod(secs, 86400)
    hrs, rem = divmod(rem, 3600)
    mins = rem // 60
    if days > 0:
        return f"{days}d {hrs}h {mins}m"
    if hrs > 0:
        return f"{hrs}h {mins}m"
    return f"{mins}m"


def _get_os():
    sysname = platform.system()
    if sysname == "Darwin":
        ver = _run(["sw_vers", "-productVersion"])
        bld = _run(["sw_vers", "-buildVersion"])
        if ver and bld:
            return f"macOS {ver} ({bld})"
        return f"macOS {ver}" if ver else "macOS"
    if sysname == "Linux":
        for line in _read_text("/etc/os-release").splitlines():
            if line.startswith("PRETTY_NAME="):
                return line.split("=", 1)[1].strip().strip('"')
        return f"Linux {platform.release()}"
    return f"{sysname} {platform.release()}".strip()


def _get_model():
    sysname = platform.system()
    if sysname == "Darwin":
        return _run(["sysctl", "-n", "hw.model"])
    if sysname == "Linux":
        name = _read_text("/sys/devices/virtual/dmi/id/product_name")
        return name
    return ""


def _get_cpu_brand():
    sysname = platform.system()
    if sysname == "Darwin":
        return _run(["sysctl", "-n", "machdep.cpu.brand_string"])
    if sysname == "Linux":
        for line in _read_text("/proc/cpuinfo").splitlines():
            if line.startswith("model name"):
                return line.split(":", 1)[1].strip()
    return ""


def _get_uptime():
    sysname = platform.system()
    if sysname == "Darwin":
        out = _run(["sysctl", "-n", "kern.boottime"])
        m = re.search(r"sec\s*=\s*(\d+)", out)
        if m:
            return _fmt_uptime(time.time() - int(m.group(1)))
    elif sysname == "Linux":
        raw = _read_text("/proc/uptime")
        if raw:
            try:
                return _fmt_uptime(float(raw.split()[0]))
            except (ValueError, IndexError):
                pass
    return "?"


def _get_load():
    try:
        a, b, c = os.getloadavg()
        return f"{a:.2f} {b:.2f} {c:.2f}", a
    except (OSError, AttributeError):
        return "?", 0.0


def _get_ram_info():
    """Return (short_summary, detail_rows)."""
    sysname = platform.system()
    rows = []
    if sysname == "Darwin":
        total_raw = _run(["sysctl", "-n", "hw.memsize"])
        total = int(total_raw) if total_raw.isdigit() else 0
        vm = _run(["vm_stat"])
        page_m = re.search(r"page size of (\d+) bytes", vm)
        page = int(page_m.group(1)) if page_m else 4096
        pages = {}
        for line in vm.splitlines():
            m = re.match(r"(.+?):\s+(\d+)\.", line)
            if m:
                pages[m.group(1).strip()] = int(m.group(2))
        active = pages.get("Pages active", 0) * page
        wired = pages.get("Pages wired down", 0) * page
        comp = pages.get("Pages occupied by compressor", 0) * page
        used = active + wired + comp
        if total:
            short = f"{total / (1024 ** 3):.0f} GB"
            rows.append(("RAM", f"{_fmt_bytes_gb(used)}/{_fmt_bytes_gb(total)} ({used * 100 // total}%)"))
            rows.append(("MEM", f"act {_fmt_bytes_gb(active)} wir {_fmt_bytes_gb(wired)} cmp {_fmt_bytes_gb(comp)}"))
        else:
            short = "?"
        swap = _run(["sysctl", "-n", "vm.swapusage"])
        if swap:
            sm = re.search(r"used\s*=\s*([\d.]+)([MGK])", swap)
            tm = re.search(r"total\s*=\s*([\d.]+)([MGK])", swap)
            if sm and tm:
                def _fmt_sw(val, unit):
                    v = float(val)
                    if unit == "M" and v >= 1024:
                        return f"{v / 1024:.1f}G"
                    return f"{v:.0f}{unit}"
                rows.append(("SWAP", f"{_fmt_sw(sm.group(1), sm.group(2))}/{_fmt_sw(tm.group(1), tm.group(2))}"))
        return short, rows
    if sysname == "Linux":
        info = {}
        for line in _read_text("/proc/meminfo").splitlines():
            parts = line.split()
            if len(parts) >= 2 and parts[1].isdigit():
                info[parts[0].rstrip(":")] = int(parts[1]) * 1024
        total = info.get("MemTotal", 0)
        avail = info.get("MemAvailable", info.get("MemFree", 0))
        used = max(0, total - avail)
        swap_t = info.get("SwapTotal", 0)
        swap_f = info.get("SwapFree", 0)
        if total:
            short = f"{total / (1024 ** 3):.0f} GB"
            rows.append(("RAM", f"{_fmt_bytes_gb(used)}/{_fmt_bytes_gb(total)} ({used * 100 // total}%)"))
            if swap_t:
                rows.append(("SWAP", f"{_fmt_bytes_gb(swap_t - swap_f)}/{_fmt_bytes_gb(swap_t)}"))
            return short, rows
    return "?", rows


def _get_disk_info():
    """Return (short_summary, free_gb, used_pct, detail_rows)."""
    try:
        usage = shutil.disk_usage("/")
        free_gb = usage.free / (1024 ** 3)
        used_pct = int(usage.used * 100 / usage.total) if usage.total else 0
        short = f"{free_gb:.0f}G free"
        rows = [("DISK /", f"{_fmt_bytes_gb(usage.used)}/{_fmt_bytes_gb(usage.total)} ({used_pct}% used)")]
        return short, free_gb, used_pct, rows
    except OSError:
        return "?", -1.0, -1, []


def _get_serial(redact):
    if redact:
        return "[redacted]"
    sysname = platform.system()
    if sysname == "Darwin":
        out = _run(["ioreg", "-rd1", "-c", "IOPlatformExpertDevice"], timeout=4)
        m = re.search(r'"IOPlatformSerialNumber"\s*=\s*"([^"]+)"', out)
        return m.group(1) if m else ""
    if sysname == "Linux":
        return _read_text("/sys/devices/virtual/dmi/id/product_serial")
    return ""


def _collect_pwr(level, notes):
    """Return (battery_short, rows)."""
    sysname = platform.system()
    rows = []
    short = "?"
    health_pct = None
    if sysname == "Darwin":
        out = _run(["pmset", "-g", "batt"])
        m = re.search(r"(\d+%)", out)
        pct = int(m.group(1).rstrip("%")) if m else None
        if m:
            lo = out.lower()
            if "charging" in lo and "discharging" not in lo:
                short = f"{m.group(1)} chg"
                state = "charging"
            elif "discharging" in lo:
                short = f"{m.group(1)} bat"
                state = "discharging"
            else:
                short = f"{m.group(1)} AC"
                state = "AC/full"
            rows.append(("BATT", f"{pct}% {state}"))
            if pct is not None and pct < 20:
                notes.append(("WARN", "LOW_BATTERY", "Laptop battery reported below 20%."))
        elif "AC Power" in out:
            short = "AC"
            rows.append(("BATT", "AC power (no battery)"))

        tm = re.search(r"(\d+:\d+)\s+remaining", out)
        if tm:
            rows.append(("REMAIN", tm.group(1)))

        ioreg_b = _run(["ioreg", "-rn", "AppleSmartBattery"], timeout=4)
        cm = re.search(r'"CycleCount"\s*=\s*(\d+)', ioreg_b)
        if cm:
            rows.append(("CYCLES", cm.group(1)))
        max_m = re.search(r'"AppleRawMaxCapacity"\s*=\s*(\d+)', ioreg_b) or re.search(r'"MaxCapacity"\s*=\s*(\d+)', ioreg_b)
        des_m = re.search(r'"DesignCapacity"\s*=\s*(\d+)', ioreg_b)
        if max_m and des_m and int(des_m.group(1)) > 0:
            mx, ds = int(max_m.group(1)), int(des_m.group(1))
            health_pct = round(mx * 100 / ds)
            rows.append(("HEALTH", f"{health_pct}% ({mx}/{ds} mAh)"))
        temp_m = re.search(r'"Temperature"\s*=\s*(\d+)', ioreg_b)
        if temp_m:
            # AppleSmartBattery reports centi-Kelvin or centi-Celsius depending on model.
            raw_t = int(temp_m.group(1))
            c = raw_t / 100.0 - 273.15 if raw_t > 20000 else raw_t / 100.0
            if -10 < c < 110:
                rows.append(("BATT T", f"{c:.1f} C"))
        amp_m = re.search(r'"InstantAmperage"\s*=\s*(-?\d+)', ioreg_b)
        volt_m = re.search(r'"Voltage"\s*=\s*(\d+)', ioreg_b)
        if amp_m and volt_m:
            amp = int(amp_m.group(1))
            # Handle 64-bit unsigned wrap on Apple Silicon InstantAmperage.
            if amp > (1 << 62):
                amp -= (1 << 64)
            watts = abs(amp * int(volt_m.group(1))) / 1_000_000.0
            if watts < 250:
                rows.append(("POWER", f"{watts:.1f} W"))
        if level in ("standard", "deep"):
            therm = _run(["pmset", "-g", "therm"], timeout=3)
            lm = re.search(r"CPU_Speed_Limit\s*=\s*(\d+)", therm)
            if lm:
                lim = int(lm.group(1))
                rows.append(("THERM", f"CPU limit {lim}%"))
                if lim < 100:
                    notes.append(("WARN", "THERM_LIMIT", f"Thermal throttling active ({lim}%)."))
            elif "No thermal warning" in therm:
                rows.append(("THERM", "nominal"))
    elif sysname == "Linux":
        base = "/sys/class/power_supply"
        try:
            for name in sorted(os.listdir(base)):
                if name.startswith("BAT"):
                    d = os.path.join(base, name)
                    cap = _read_text(os.path.join(d, "capacity"))
                    st = _read_text(os.path.join(d, "status"))
                    cyc = _read_text(os.path.join(d, "cycle_count"))
                    ef = _read_text(os.path.join(d, "energy_full")) or _read_text(os.path.join(d, "charge_full"))
                    ed = _read_text(os.path.join(d, "energy_full_design")) or _read_text(os.path.join(d, "charge_full_design"))
                    pw = _read_text(os.path.join(d, "power_now"))
                    if cap:
                        short = f"{cap}% {st[:3].lower()}" if st else f"{cap}%"
                        rows.append(("BATT", f"{cap}% {st}".strip()))
                        if cap.isdigit() and int(cap) < 20:
                            notes.append(("WARN", "LOW_BATTERY", "Laptop battery reported below 20%."))
                    if cyc:
                        rows.append(("CYCLES", cyc))
                    if ef.isdigit() and ed.isdigit() and int(ed) > 0:
                        health_pct = round(int(ef) * 100 / int(ed))
                        rows.append(("HEALTH", f"{health_pct}%"))
                    if pw.isdigit():
                        rows.append(("POWER", f"{int(pw) / 1_000_000.0:.1f} W"))
                    break
        except OSError:
            pass
        if level in ("standard", "deep"):
            tz = "/sys/class/thermal"
            try:
                for name in sorted(os.listdir(tz)):
                    if name.startswith("thermal_zone"):
                        t = _read_text(os.path.join(tz, name, "temp"))
                        if t.isdigit():
                            rows.append(("THERM", f"{int(t) / 1000.0:.1f} C"))
                            break
            except OSError:
                pass

    if health_pct is not None and health_pct < 80:
        notes.append(("WARN", "BATT_HEALTH", f"Battery max capacity at {health_pct}%."))
    return short, rows


def _get_ip():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("10.255.255.255", 1))
        return s.getsockname()[0]
    except OSError:
        return "127.0.0.1"
    finally:
        s.close()


def _collect_net(level, redact, notes):
    """Return (ip_short, rows)."""
    sysname = platform.system()
    raw_ip = _get_ip()
    ip_short = _mask_ip(raw_ip, redact)
    rows = [("IP", ip_short)]
    if level == "passive":
        return ip_short, rows

    gw = ""
    iface = ""
    if sysname == "Darwin":
        rt = _run(["route", "-n", "get", "default"], timeout=3)
        gm = re.search(r"gateway:\s*(\S+)", rt)
        im = re.search(r"interface:\s*(\S+)", rt)
        gw = gm.group(1) if gm else ""
        iface = im.group(1) if im else ""
        if iface:
            rows.append(("IFACE", iface))
        if gw:
            rows.append(("GW", _mask_ip(gw, redact)))
        dns_out = _run(["scutil", "--dns"], timeout=3)
        ns = []
        for m in re.finditer(r"nameserver\[\d+\]\s*:\s*(\S+)", dns_out):
            if m.group(1) not in ns:
                ns.append(m.group(1))
            if len(ns) >= 2:
                break
        if ns:
            rows.append(("DNS", ", ".join(_mask_ip(x, redact) for x in ns)))
        if iface:
            ipcfg = _run(["ipconfig", "getsummary", iface], timeout=3)
            ssid_m = re.search(r"^\s*SSID\s*:\s*(.+)$", ipcfg, re.M)
            rssi_m = re.search(r"^\s*RSSI\s*:\s*(-?\d+)", ipcfg, re.M)
            if ssid_m:
                ssid = ssid_m.group(1).strip()
                if redact:
                    ssid = "[redacted]"
                val = f"{ssid} ({rssi_m.group(1)}dBm)" if rssi_m else ssid
                rows.append(("WIFI", val))
        lsof = _run(["lsof", "-nP", "-iTCP", "-sTCP:LISTEN"], timeout=4)
        ports = []
        seen = set()
        for line in lsof.splitlines()[1:]:
            parts = line.split()
            if len(parts) < 9:
                continue
            proc = parts[0]
            addr = parts[8]
            pm = re.search(r":(\d+)$", addr)
            if pm:
                key = (int(pm.group(1)), proc)
                if key not in seen:
                    seen.add(key)
                    ports.append(key)
        ports.sort()
        if ports:
            rows.append(("LISTEN", f"{len(ports)} TCP ports"))
            for port, proc in ports[:6]:
                rows.append(("PORT", f":{port} {proc}"))
            if len(ports) >= 15:
                notes.append(("WARN", "MANY_PORTS", f"{len(ports)} TCP listening ports open."))
        if level == "deep":
            est = _run(["lsof", "-nP", "-iTCP", "-sTCP:ESTABLISHED"], timeout=4)
            conns = []
            for line in est.splitlines()[1:]:
                parts = line.split()
                if len(parts) >= 9 and "->" in parts[8]:
                    remote = parts[8].split("->", 1)[1]
                    if redact:
                        remote = re.sub(r"^(\[[^\]]+\]|[^:]+)", "[host]", remote)
                    conns.append(f"{parts[0]} -> {remote}")
            rows.append(("CONNS", f"{len(conns)} established"))
            for c in conns[:4]:
                rows.append(("SOCK", c))
    elif sysname == "Linux":
        rt = _run(["ip", "route", "show", "default"], timeout=3)
        parts = rt.split()
        if "dev" in parts:
            iface = parts[parts.index("dev") + 1]
            rows.append(("IFACE", iface))
        if "via" in parts:
            gw = parts[parts.index("via") + 1]
            rows.append(("GW", _mask_ip(gw, redact)))
        ns = []
        for line in _read_text("/etc/resolv.conf").splitlines():
            if line.startswith("nameserver"):
                sp = line.split()
                if len(sp) >= 2:
                    ns.append(_mask_ip(sp[1], redact))
            if len(ns) >= 2:
                break
        if ns:
            rows.append(("DNS", ", ".join(ns)))
        ss = _run(["ss", "-tlnH"], timeout=3)
        ports = []
        for line in ss.splitlines():
            sp = line.split()
            if len(sp) >= 4:
                pm = re.search(r":(\d+)$", sp[3])
                if pm and pm.group(1) not in ports:
                    ports.append(pm.group(1))
        if ports:
            rows.append(("LISTEN", f"{len(ports)} TCP ports"))
            for p in ports[:6]:
                rows.append(("PORT", f":{p}"))
            if len(ports) >= 15:
                notes.append(("WARN", "MANY_PORTS", f"{len(ports)} TCP listening ports open."))
        if level == "deep":
            est = _run(["ss", "-tnH", "state", "established"], timeout=3)
            conns = [ln.split()[3] for ln in est.splitlines() if len(ln.split()) >= 4]
            rows.append(("CONNS", f"{len(conns)} established"))
            for remote in conns[:4]:
                if redact:
                    remote = re.sub(r"^(\[[^\]]+\]|[^:]+)", "[host]", remote)
                rows.append(("SOCK", remote))
    return ip_short, rows


def _collect_usb():
    """Return (usb_short, rows)."""
    sysname = platform.system()
    rows = []
    if sysname == "Darwin":
        out = _run(["ioreg", "-p", "IOUSB", "-l", "-w", "0"], timeout=5)
        # Split into device blocks roughly by "+-o " nodes.
        blocks = re.split(r"(?=\+-o\s)", out)
        devices = []
        for blk in blocks:
            nm = re.search(r'"USB Product Name"\s*=\s*"([^"]+)"', blk)
            if not nm:
                continue
            vm = re.search(r'"idVendor"\s*=\s*(\d+)', blk)
            pm = re.search(r'"idProduct"\s*=\s*(\d+)', blk)
            sm = re.search(r'"Device Speed"\s*=\s*(\d+)', blk)
            vid = f"{int(vm.group(1)):04X}" if vm else "????"
            pid = f"{int(pm.group(1)):04X}" if pm else "????"
            spd_map = {"0": "1.5M", "1": "12M", "2": "480M", "3": "5G", "4": "10G"}
            spd = spd_map.get(sm.group(1), "") if sm else ""
            devices.append((nm.group(1), f"{vid}:{pid}", spd))
        short = f"{len(devices)} dev"
        rows.append(("COUNT", short))
        for i, (name, vp, spd) in enumerate(devices[:10]):
            tail = f" {spd}" if spd else ""
            rows.append((f"DEV{i + 1}", f"{vp}{tail} {name}"))
        return short, rows
    if sysname == "Linux":
        out = _run(["lsusb"], timeout=4)
        lines = [ln.strip() for ln in out.splitlines() if ln.strip()]
        short = f"{len(lines)} dev"
        rows.append(("COUNT", short))
        for i, ln in enumerate(lines[:10]):
            m = re.search(r"ID\s+([0-9a-fA-F:]{9})\s*(.*)", ln)
            if m:
                rows.append((f"DEV{i + 1}", f"{m.group(1).upper()} {m.group(2)}"))
            else:
                rows.append((f"DEV{i + 1}", ln))
        return short, rows
    return "?", rows


def _collect_procs(redact):
    rows = []
    out = _run(["ps", "-Ao", "pid,pcpu,pmem,comm"], timeout=4)
    lines = out.splitlines()[1:] if out else []
    parsed = []
    for ln in lines:
        parts = ln.split(None, 3)
        if len(parts) < 4:
            continue
        try:
            pid = int(parts[0])
            pcpu = float(parts[1])
            pmem = float(parts[2])
        except ValueError:
            continue
        comm = parts[3].strip()
        if redact:
            comm = os.path.basename(comm)
        else:
            comm = os.path.basename(comm) if len(comm) > 28 else comm
        parsed.append((pid, pcpu, pmem, comm))
    rows.append(("COUNT", f"{len(parsed)} processes"))
    for pid, pcpu, pmem, comm in sorted(parsed, key=lambda x: x[1], reverse=True)[:5]:
        rows.append(("CPU", f"{pcpu:4.1f}% {comm} ({pid})"))
    for pid, pcpu, pmem, comm in sorted(parsed, key=lambda x: x[2], reverse=True)[:5]:
        rows.append(("MEM", f"{pmem:4.1f}% {comm} ({pid})"))
    return rows


def _collect_sec(notes):
    sysname = platform.system()
    rows = []
    if sysname == "Darwin":
        sip = _run_any(["csrutil", "status"], timeout=3)
        if "enabled" in sip.lower():
            rows.append(("SIP", "enabled"))
        elif "disabled" in sip.lower():
            rows.append(("SIP", "disabled"))
            notes.append(("WARN", "SEC_SIP_OFF", "System Integrity Protection is disabled."))

        fv = _run_any(["fdesetup", "status"], timeout=3)
        if "on." in fv.lower() or "filevault is on" in fv.lower():
            rows.append(("FILEVAULT", "on"))
        elif "off" in fv.lower():
            rows.append(("FILEVAULT", "off"))
            notes.append(("WARN", "SEC_FV_OFF", "FileVault disk encryption is off."))

        gk = _run_any(["spctl", "--status"], timeout=3)
        if "enabled" in gk.lower():
            rows.append(("GATEKEEP", "enabled"))
        elif "disabled" in gk.lower():
            rows.append(("GATEKEEP", "disabled"))
            notes.append(("WARN", "SEC_GK_OFF", "Gatekeeper app checks disabled."))

        fw = _run_any(["/usr/libexec/ApplicationFirewall/socketfilterfw", "--getglobalstate"], timeout=3)
        if "enabled" in fw.lower():
            rows.append(("FIREWALL", "enabled"))
        elif "disabled" in fw.lower():
            rows.append(("FIREWALL", "disabled"))
            notes.append(("WARN", "SEC_FW_OFF", "macOS application firewall is off."))

        la_user = os.path.expanduser("~/Library/LaunchAgents")
        la_sys = "/Library/LaunchAgents"
        ld_sys = "/Library/LaunchDaemons"
        def _count_plists(d):
            try:
                return sum(1 for x in os.listdir(d) if x.endswith(".plist"))
            except OSError:
                return 0
        c_u, c_s, c_d = _count_plists(la_user), _count_plists(la_sys), _count_plists(ld_sys)
        rows.append(("PERSIST", f"u:{c_u} s:{c_s} d:{c_d} agents"))

        ssh = _run(["lsof", "-nP", "-iTCP:22", "-sTCP:LISTEN"], timeout=3)
        rows.append(("SSH", "listening" if len(ssh.splitlines()) > 1 else "closed"))

        logs = _run(
            ["/usr/bin/log", "show", "--last", "5m", "--style", "compact",
             "--predicate", "messageType == 16"],
            timeout=4,
        )
        if logs:
            n_err = max(0, len(logs.splitlines()) - 1)
            rows.append(("ERR 5M", f"{n_err} error lines"))
        else:
            rows.append(("ERR 5M", "unavailable"))
    elif sysname == "Linux":
        sel = _run(["getenforce"], timeout=2)
        if sel:
            rows.append(("SELINUX", sel.lower()))
        aa = _read_text("/sys/module/apparmor/parameters/enabled")
        if aa:
            rows.append(("APPARMOR", "enabled" if aa.upper().startswith("Y") else "disabled"))
        ufw = _run_any(["ufw", "status"], timeout=2)
        if "active" in ufw.lower():
            rows.append(("FIREWALL", "inactive" if "inactive" in ufw.lower() else "active"))
        ssh = _run(["ss", "-tlnH", "sport = :22"], timeout=2)
        rows.append(("SSH", "listening" if ssh else "closed"))
        jc = _run(["journalctl", "-p", "err", "--since", "5 min ago", "--no-pager", "-q"], timeout=3)
        if jc:
            rows.append(("ERR 5M", f"{len(jc.splitlines())} error lines"))
    return rows


def resolve_categories(level, only_arg):
    if only_arg:
        cats = []
        for raw in only_arg.split(","):
            c = raw.strip().lower()
            if not c:
                continue
            if c not in ALL_CATS:
                raise ValueError(f"unknown category '{c}' (valid: {', '.join(ALL_CATS)})")
            if c not in cats:
                cats.append(c)
        if not cats:
            raise ValueError("--only requires at least one category")
        return tuple(cats)
    return LEVEL_CATS[level]


def collect_report(level="standard", only=None, redact=False):
    cats = resolve_categories(level, only)
    ncpu = os.cpu_count() or 0
    host = "[redacted]" if redact else socket.gethostname()
    os_name = _get_os()
    arch = platform.machine()
    cpu_short = f"{ncpu} cores" if ncpu else "?"
    kern = platform.release()
    when = datetime.now().strftime("%Y-%m-%d %H:%M")

    notes = [("INFO", "DIAG_META", f"level={level} cats={','.join(cats)} redact={'on' if redact else 'off'}")]
    rows = []

    ram_short = "?"
    disk_short = "?"
    batt_short = "?"
    ip_short = "?"
    usb_short = "?"

    if "sys" in cats:
        model = _get_model()
        brand = _get_cpu_brand()
        uptime = _get_uptime()
        load_str, load1 = _get_load()
        ram_short, ram_rows = _get_ram_info()
        disk_short, free_gb, used_pct, disk_rows = _get_disk_info()
        if model:
            rows.append(("SYS", "MODEL", model))
        if brand:
            rows.append(("SYS", "CPU", brand))
        rows.append(("SYS", "UPTIME", uptime))
        rows.append(("SYS", "LOAD", load_str))
        if ncpu and load1 > ncpu * 1.5:
            notes.append(("WARN", "HIGH_LOAD", f"1m load {load1:.1f} exceeds {ncpu} cores."))
        for k, v in ram_rows:
            rows.append(("SYS", k, v))
        for k, v in disk_rows:
            rows.append(("SYS", k, v))
        if free_gb >= 0 and (free_gb < 10.0 or used_pct >= 90):
            notes.append(("WARN", "LOW_DISK", f"Root disk {free_gb:.1f}G free ({used_pct}% used)."))
        if level == "deep":
            ser = _get_serial(redact)
            if ser:
                rows.append(("SYS", "SERIAL", ser))

    if "pwr" in cats:
        batt_short, pwr_rows = _collect_pwr(level, notes)
        for k, v in pwr_rows:
            rows.append(("PWR", k, v))

    if "net" in cats:
        ip_short, net_rows = _collect_net(level, redact, notes)
        for k, v in net_rows:
            rows.append(("NET", k, v))

    if "usb" in cats:
        usb_short, usb_rows = _collect_usb()
        for k, v in usb_rows:
            rows.append(("USB", k, v))

    if "proc" in cats:
        for k, v in _collect_procs(redact):
            rows.append(("PROC", k, v))

    if "sec" in cats:
        for k, v in _collect_sec(notes):
            rows.append(("SEC", k, v))

    lines = [
        f"host={_clean(host, 44)}",
        f"os={_clean(os_name, 44)}",
        f"arch={_clean(arch, 32)}",
        f"cpu={_clean(cpu_short, 16)}",
        f"ram={_clean(ram_short, 24)}",
        f"disk={_clean(disk_short, 24)}",
        f"battery={_clean(batt_short, 16)}",
        f"ip={_clean(ip_short, 24)}",
        f"usb={_clean(usb_short, 16)}",
        f"kernel={_clean(kern, 11)}",
        f"time={_clean(when, 20)}",
        f"level={level}",
        f"cats={','.join(cats)}",
        f"redacted={'1' if redact else '0'}",
    ]
    for cat, label, value in rows[:64]:
        lines.append(f"row={_clean(cat, 7)}|{_clean(label, 18)}|{_clean(value, 70)}")
    for sev, code, text in notes[:12]:
        lines.append(f"note={sev}|{_clean(code, 18)}|{_clean(text, 70)}")
    return "\n".join(lines) + "\n"


def connected_serials():
    out = _run(["adb", "devices"])
    found = []
    for line in out.splitlines()[1:]:
        parts = line.split()
        if len(parts) >= 2 and parts[1] == "device":
            found.append(parts[0])
    return found


def push_report(serial, report):
    tmp_local = None
    try:
        with tempfile.NamedTemporaryFile("w", delete=False, encoding="utf-8") as f:
            f.write(report)
            tmp_local = f.name
        remote_tmp = REMOTE_PATH + ".new"
        res = subprocess.run(
            ["adb", "-s", serial, "push", tmp_local, remote_tmp],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=10,
        )
        if res.returncode != 0:
            return False, (res.stderr or res.stdout).strip()
        mv = subprocess.run(
            ["adb", "-s", serial, "shell", f"mv -f {remote_tmp} {REMOTE_PATH}"],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, timeout=10,
        )
        if mv.returncode != 0:
            return False, (mv.stderr or mv.stdout).strip()
        return True, "ok"
    finally:
        if tmp_local and os.path.exists(tmp_local):
            os.unlink(tmp_local)


def main():
    ap = argparse.ArgumentParser(description="Push tiered laptop diagnostics to TempoTec V1 via ADB.")
    ap.add_argument("--serial", default=DEFAULT_SERIAL, help=f"ADB serial (default: {DEFAULT_SERIAL})")
    ap.add_argument("--level", choices=("passive", "standard", "deep"), default="standard",
                    help="invasiveness level (default: standard)")
    ap.add_argument("--only", default=None,
                    help="comma-separated categories: sys,pwr,net,usb,proc,sec")
    ap.add_argument("--redact", action="store_true",
                    help="mask hostname, serial, Wi-Fi SSID, IPs, and command paths")
    ap.add_argument("--once", action="store_true", help="collect and push once, then exit")
    ap.add_argument("--print", dest="print_only", action="store_true", help="print report and exit")
    ap.add_argument("--interval", type=float, default=2.0, help="watch poll interval seconds")
    args = ap.parse_args()

    try:
        resolve_categories(args.level, args.only)
    except ValueError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    if args.print_only:
        sys.stdout.write(collect_report(level=args.level, only=args.only, redact=args.redact))
        return 0

    if args.once:
        serials = connected_serials()
        if args.serial not in serials:
            print(f"error: {args.serial} not connected (found: {', '.join(serials) or 'none'})", file=sys.stderr)
            return 1
        report = collect_report(level=args.level, only=args.only, redact=args.redact)
        ok, msg = push_report(args.serial, report)
        if not ok:
            print(f"error: push failed: {msg}", file=sys.stderr)
            return 1
        print(f"pushed {REMOTE_PATH} ({args.level}{', redacted' if args.redact else ''}) to {args.serial}")
        return 0

    print(f"watching for ADB device {args.serial} (level={args.level}, redact={'on' if args.redact else 'off'})")
    was_present = False
    try:
        while True:
            present = args.serial in connected_serials()
            if present and not was_present:
                report = collect_report(level=args.level, only=args.only, redact=args.redact)
                ok, msg = push_report(args.serial, report)
                stamp = datetime.now().strftime("%H:%M:%S")
                if ok:
                    print(f"[{stamp}] pushed {REMOTE_PATH} ({args.level}) to {args.serial}")
                else:
                    print(f"[{stamp}] push failed: {msg}", file=sys.stderr)
            was_present = present
            time.sleep(max(0.5, args.interval))
    except KeyboardInterrupt:
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
