#!/usr/bin/env python3
"""Offline checks of an image made by firmware/os/build.sh. Changes nothing.

    python3 -I firmware/os/check.py STOCK.upt PLAYER BOOT IMAGE.upt

Reads the finished .upt back and compares it with the vendor's package: what
was added, removed and changed (contents, modes, owners), the kernel, the size
against the partition, and whether every program still finds its libraries.
Exit code 1 if anything is off. It cannot tell whether the image boots.
"""
from __future__ import annotations

import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "tools"))
import upt_pack  # noqa: E402
from upt_unpack import unpack  # noqa: E402

ROOTFS_PARTITION = 45 * 1024 * 1024      # mtd2, /proc/mtd
GLIBC = (2, 22)                          # the V1's libc.so.6
SCRIPTS = ["etc/init.d/rcS", "etc/init.d/rcK", "usr/bin/v1-adb", "usr/bin/v1-data",
           "usr/bin/v1-radio", "usr/bin/v1-ui", "usr/bin/v1-guard", "usr/libexec/v1os/wpa_supplicant",
           "usr/libexec/v1os/bluetoothctl"]
PICTURES = ["etc/logo.jpeg", "etc/v1-boot.raw"]
# What our scripts and the player run, and what an update over ADB needs.
MUST_RUN = """bin/busybox sbin/mdev sbin/start-stop-daemon usr/bin/cmd_jpeg_display sbin/adbserver.sh
sbin/usb_adb_enable.sh usr/bin/adbd usr/sbin/ubiattach usr/bin/flock usr/bin/setsid usr/bin/killall
bin/pidof bin/mount bin/umount sbin/ip sbin/ifconfig sbin/insmod sbin/poweroff sbin/reboot
usr/sbin/wpa_supplicant usr/sbin/wpa_cli usr/bin/bluetoothctl usr/bin/bluealsa usr/bin/bluealsa-cli
usr/bin/bluealsa-aplay usr/bin/bt_init usr/bin/bt-agent usr/bin/bt-adapter usr/bin/amixer
usr/bin/dbus-daemon usr/bin/dbus-uuidgen usr/libexec/bluetooth/bluetoothd etc/init.d/S30dbus
etc/init.d/S43wifi_bcm_init_config usr/bin/bootmode.sh etc/ota_bin/local_ota_update.sh usr/sbin/nandwrite usr/sbin/flash_erase
usr/sbin/nanddump bin/mknod bin/sed usr/bin/head usr/bin/printf""".split()

bad = 0


def report(ok: bool, what: str) -> None:
    global bad
    bad += not ok
    print(("ok    " if ok else "WRONG ") + what)


def read_image(squashfs: Path, work: Path) -> dict[str, tuple]:
    """path -> (type, mode, uid, gid, contents or link target or device numbers)."""
    dump = work / (squashfs.parent.name + ".pseudo")
    subprocess.run(["unsquashfs", "-pf", str(dump), str(squashfs)], check=True, capture_output=True)
    head, data = dump.read_bytes().split(upt_pack.DATA_MARK, 1)
    entries, hard_links = {}, {}
    for line in head.decode().splitlines():
        if not line or line.startswith("#"):
            continue
        name, kind, rest = re.match(r"((?:\\.|[^\\ ])+) (\S) (.*)", line).groups()
        path = re.sub(r"\\(.)", r"\1", name).strip("/")
        if kind == "L":
            hard_links[path] = re.sub(r"\\(.)", r"\1", rest).strip("/")
            continue
        _time, mode, uid, gid, *tail = rest.split(" ", 4)
        body: object = tail[0] if tail else ""
        if kind == "R":
            size, offset = map(int, str(body).split()[:2])
            body = data[offset:offset + size]
        entries[path] = (kind, int(mode, 8), uid, gid, body)
    entries.update({path: entries[target] for path, target in hard_links.items()})
    return entries


def elf_needs(blob: bytes) -> tuple[list[str], set[tuple[int, ...]]] | None:
    """(libraries, glibc versions asked for) of a 32-bit little-endian ELF."""
    if blob[:6] != b"\x7fELF\x01\x01":
        return None
    phoff, = struct.unpack_from("<I", blob, 28)
    phentsize, phnum = struct.unpack_from("<HH", blob, 42)
    segments = [struct.unpack_from("<IIIII", blob, phoff + i * phentsize) for i in range(phnum)]

    def at(vaddr: int) -> int:
        for kind, off, va, _pa, filesz in segments:
            if kind == 1 and va <= vaddr < va + filesz:
                return vaddr - va + off
        raise ValueError(hex(vaddr))

    dyn = next((s for s in segments if s[0] == 2), None)
    if dyn is None:
        return [], set()
    tags = [struct.unpack_from("<II", blob, dyn[1] + i) for i in range(0, dyn[4], 8)]
    one = dict(tags)
    strtab = at(one[5])

    def text(off: int) -> str:
        return blob[strtab + off:blob.index(b"\0", strtab + off)].decode()

    versions = set()
    if 0x6FFFFFFE in one:
        need = at(one[0x6FFFFFFE])
        for _ in range(one[0x6FFFFFFF]):
            _v, count, _file, aux, nxt = struct.unpack_from("<HHIII", blob, need)
            a = need + aux
            for _ in range(count):
                _hash, _flags, _other, name, anext = struct.unpack_from("<IHHII", blob, a)
                m = re.fullmatch(r"GLIBC_(\d+(?:\.\d+)+)", text(name))
                if m:
                    versions.add(tuple(map(int, m[1].split("."))))
                a += anext
            need += nxt
    return [text(v) for t, v in tags if t == 1], versions


def main() -> int:
    if len(sys.argv) != 5:
        raise SystemExit(__doc__)
    stock_upt, player, boot, new_upt = map(Path, sys.argv[1:])
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        for name, upt in (("stock", stock_upt), ("new", new_upt)):
            unpack(upt, work / name)          # raises if any MD5 in the package is wrong
        report(True, "every MD5 in the package matches")
        same = (work / "stock/xImage").read_bytes() == (work / "new/xImage").read_bytes()
        report(same, "the kernel is the vendor's, byte for byte")
        report(upt_pack.stock_extras(stock_upt) == upt_pack.stock_extras(new_upt),
               "the updater's compatibility file is carried over")
        size = (work / "new/rootfs.squashfs").stat().st_size
        report(size <= ROOTFS_PARTITION,
               f"rootfs {size:,} bytes, partition {ROOTFS_PARTITION:,} "
               f"(vendor's {(work / 'stock/rootfs.squashfs').stat().st_size:,})")
        report(upt_pack.squashfs_params(work / "stock/rootfs.squashfs")
               == upt_pack.squashfs_params(work / "new/rootfs.squashfs"),
               "same squashfs compression and block size as the vendor's")
        old = read_image(work / "stock/rootfs.squashfs", work)
        new = read_image(work / "new/rootfs.squashfs", work)

    ours = {s: (HERE / "rootfs" / s).read_bytes() for s in SCRIPTS + PICTURES}
    ours["usr/bin/hiby_player.sh"] = (HERE.parent / "tools/device/v1-player-launcher").read_bytes()
    ours["usr/bin/v1-usbdisk"] = (HERE.parent / "tools/device/v1-usbdisk").read_bytes()
    ours["usr/bin/v1-usbdac"] = (HERE.parent / "tools/device/v1-usbdac").read_bytes()
    btdac = HERE.parent / "tools/device/bt-dac.sh"            # a release
    if not btdac.exists():
        btdac = HERE.parent.parent / "player/tools/bt-dac.sh"  # a clone
    ours["usr/bin/v1-bt-dac"] = btdac.read_bytes()
    hid = HERE.parent / "tools/device/v1-hid"
    if not hid.exists():
        hid = HERE.parent.parent / "player/tools/device/v1-hid"
    ours["usr/bin/v1-hid"] = hid.read_bytes()
    ours["usr/bin/v1-player"] = player.read_bytes()
    ours["usr/bin/v1-boot"] = boot.read_bytes()
    find = player.parent / "v1-find.v1"
    ours["usr/bin/v1-find"] = find.read_bytes()
    ours["usr/bin/v1-sync"] = (HERE.parent / "sync/v1-sync").read_bytes()
    removed = [line.strip("/") for line in (HERE / "remove.txt").read_text().split("\n")
               if line and not line.startswith("#")]

    gone = {p for p in old if p not in new}
    wanted = {p for p in old if any(p == r or p.startswith(r + "/") for r in removed)}
    report(gone == wanted, f"removed: exactly the list ({len(gone)} entries) {sorted(gone ^ wanted)[:5]}")
    extra = {p for p in new if p not in old} - set(ours) - {"usr/libexec/v1os"}
    report(not extra, f"added: only our files {sorted(extra)[:5]}")
    touched = {p for p in new if p in old and new[p] != old[p]} - set(ours)
    report(not touched, f"every other file, mode, owner and link is the vendor's "
                        f"({len(new) - len(ours)} entries) {sorted(touched)[:5]}")
    wrong = [p for p, blob in ours.items()
             if new.get(p) != ("R", 0o644 if p in PICTURES else 0o755, "0", "0", blob)]
    report(not wrong, f"our {len(ours)} files: contents, modes and owner {wrong}")

    def find(path: str) -> str | None:
        """Follow links; None if it does not end at something in the image."""
        for _ in range(10):
            parts, done = path.split("/"), []
            for i, part in enumerate(parts):
                here = "/".join(done + [part])
                entry = new.get(here)
                if entry is None:
                    return None
                if entry[0].upper() == "S":
                    target = entry[4]
                    base = [] if target.startswith("/") else list(done)
                    for t in target.strip("/").split("/") + parts[i + 1:]:
                        if t == "..":
                            base = base[:-1]
                        elif t not in ("", "."):
                            base.append(t)
                    path = "/".join(base)
                    break
                done.append(part)
            else:
                return path
        return None

    missing = [p for p in MUST_RUN if not (find(p) and new[find(p)][1] & 0o111)]
    report(not missing, f"{len(MUST_RUN)} programs the system needs are there and executable {missing}")

    def modules(text: bytes, pattern: str) -> list[str]:
        return re.findall(pattern, text.decode(), re.M)
    vendor = modules(new["module_driver/driver_default_init_script.sh"][4], r"^sh (\S+)\.sh")
    mine = re.search(r'^MODULES="(.*)"$', ours["etc/init.d/rcS"].decode(), re.M)[1].split()
    report(mine == [m for m in vendor if m != "cywdhd"],
           f"driver list: the vendor's {len(vendor)} in the same order, without cywdhd")
    ko = [m for m in vendor
          if not all(find("module_driver/" + k) for k in
                     re.findall(r"^\s*insmod (\S+\.ko)", new[f"module_driver/{m}.sh"][4].decode(), re.M))]
    report(not ko, f"every driver file is there {ko}")

    old_lost, lost, newest = set(), set(), (0,)
    libs = ("lib", "usr/lib")

    def unmet(image: dict[str, tuple], blob: bytes, own: str) -> set[str]:
        dirs = {*libs, own}
        return {n for n in elf_needs(blob)[0] if not any(f"{d}/{n}" in image for d in dirs)}
    count = 0
    for image, out in ((old, old_lost), (new, lost)):
        for p, e in image.items():
            if e[0] == "R" and elf_needs(e[4]) is not None:
                out |= {(p, n) for n in unmet(image, e[4], p.rpartition("/")[0])}
                if image is new:
                    count += 1
                    newest = max([newest, *elf_needs(e[4])[1]])
    report(not lost - old_lost, f"{count} ELF files: none lost a library {sorted(lost - old_lost)[:5]}")
    report(newest <= GLIBC, f"newest glibc symbol asked for: {'.'.join(map(str, newest))} (the V1 has 2.22)")
    needs, _ = elf_needs(ours["usr/bin/v1-player"])
    report(not unmet(new, ours["usr/bin/v1-player"], ""), f"spare player's libraries: {' '.join(needs)}")

    report((HERE / "rootfs/etc/v1-boot.raw").stat().st_size == 240 * 320 * 2, "the spare start-up picture has the panel's size")

    print("nothing wrong found; whether it boots is still unproven" if not bad else f"{bad} wrong")
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())
