#!/usr/bin/env python3
"""Find a TempoTec V1 on USB (macOS) and report what it exposes.

Read-only: uses system_profiler and diskutil, writes nothing to the device.
"""
from __future__ import annotations

import argparse
import json
import plistlib
import subprocess
import sys
from dataclasses import asdict, dataclass, field

V1_VID, V1_PID = 0x22E1, 0x0101  # observed 2026-12-01, normal (player) mode
INGENIC_BOOTROM_VID = 0xA108  # Ingenic boot-ROM USB boot mode (any Ingenic SoC)
# enable-adb firmware: S440adb's gadget. 18d1:d002 is Google's generic ADB ID,
# so also require the product string S440adb sets, or any Android phone matches.
ADB_VID, ADB_PID, ADB_PRODUCT = 0x18D1, 0xD002, "composite-adb"


@dataclass
class UsbDevice:
    name: str
    vid: int
    pid: int
    location: str
    speed: str
    serial: str | None
    bsd_names: list[str] = field(default_factory=list)


def _hex(value: str | None) -> int:
    # system_profiler gives "0x22e1" or "0x22e1  (Vendor Name)"
    return int((value or "0").split()[0], 16)


def list_usb_devices() -> list[UsbDevice]:
    out = subprocess.run(
        ["system_profiler", "-json", "SPUSBHostDataType"],
        check=True, capture_output=True, text=True,
    ).stdout
    found: list[UsbDevice] = []

    def walk(nodes: list[dict]) -> None:
        for n in nodes:
            if "USBDeviceKeyVendorID" in n:
                serial = n.get("USBDeviceKeySerialNumber")
                found.append(UsbDevice(
                    name=n.get("_name", "?"),
                    vid=_hex(n.get("USBDeviceKeyVendorID")),
                    pid=_hex(n.get("USBDeviceKeyProductID")),
                    location=n.get("USBKeyLocationID", "?"),
                    speed=n.get("USBDeviceKeyLinkSpeed", "?"),
                    serial=None if serial in (None, "Not Provided") else serial,
                    bsd_names=[m.get("bsd_name") for m in n.get("Media", []) if m.get("bsd_name")],
                ))
            walk(n.get("_items", []))

    walk(json.loads(out).get("SPUSBHostDataType", []))
    return found


def classify(dev: UsbDevice) -> str | None:
    """Return the V1's mode for this USB device, or None if it isn't a V1.

    Modes: "player" (normal HiBy OS, mass storage), "adb" (enable-adb
    firmware, USB storage off until `adboff`) or "bootrom" (Ingenic USB boot).
    """
    if (dev.vid, dev.pid) == (V1_VID, V1_PID):
        return "player"
    if (dev.vid, dev.pid, dev.name) == (ADB_VID, ADB_PID, ADB_PRODUCT):
        return "adb"
    # Any PID under Ingenic's VID: the X1600E boot-ROM PID is still unknown,
    # so missing the recovery device would cost more than a false positive.
    if dev.vid == INGENIC_BOOTROM_VID:
        return "bootrom"
    return None


def usb_disks() -> list[dict]:
    """External USB disks with their media name, which identifies the V1 storage."""
    plist = plistlib.loads(subprocess.run(
        ["diskutil", "list", "-plist", "external", "physical"],
        check=True, capture_output=True,
    ).stdout)
    disks = []
    for disk in plist.get("WholeDisks", []):
        info = plistlib.loads(subprocess.run(
            ["diskutil", "info", "-plist", disk], check=True, capture_output=True,
        ).stdout)
        if info.get("BusProtocol") == "USB":
            disks.append({
                "device": info.get("DeviceNode"),
                "media_name": info.get("MediaName"),
                "size_bytes": info.get("TotalSize"),
            })
    return disks


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--json", action="store_true", help="print JSON")
    args = ap.parse_args()

    hits = [(mode, d) for d in list_usb_devices() if (mode := classify(d))]
    report = {
        "devices": [{"mode": m, **asdict(d), "vid": f"{d.vid:04x}", "pid": f"{d.pid:04x}"} for m, d in hits],
        "usb_disks": usb_disks(),
    }
    if args.json:
        print(json.dumps(report, indent=2))
    elif not hits:
        print("No V1 found. Is it connected with a data cable and unlocked?")
    else:
        for m, d in hits:
            print(f"[{m}] {d.vid:04x}:{d.pid:04x} at {d.location}, {d.speed}, serial={d.serial}")
        for disk in report["usb_disks"]:
            print(f"  disk {disk['device']}: {disk['media_name']} ({disk['size_bytes'] / 1e9:.1f} GB)")
    return 0 if hits else 1


if __name__ == "__main__":
    sys.exit(main())
