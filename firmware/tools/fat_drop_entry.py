#!/usr/bin/env python3
"""Mark one entry of a FAT32 root directory as deleted, touching nothing else.

Written for the V1's card after a reset mid-write left /.rockbox's subtree
pointing at garbage (2026-12-02): deleting it through a file system driver
would follow those pointers and could free clusters of other files. This only
sets the first byte of the entry's long-name records and its 8.3 record to
0xE5. Its clusters are left as they are; `fsck_msdos` then reports them as
lost clusters and frees them, without walking the garbage.

    python3 -I firmware/tools/fat_drop_entry.py /dev/rdisk4s1 .rockbox            # dry run
    sudo python3 -I firmware/tools/fat_drop_entry.py /dev/rdisk4s1 .rockbox --write BACKUP
    sudo python3 -I firmware/tools/fat_drop_entry.py /dev/rdisk4s1 --restore BACKUP

--write saves every sector it changes to BACKUP first (offset + original
bytes); --restore writes them back. The volume must not be mounted.
"""
from __future__ import annotations

import argparse
import os
import struct
import subprocess
import sys

DELETED = 0xE5
LFN_ATTR = 0x0F
ENTRY = 32


class Fat32:
    def __init__(self, fd: int):
        self.fd = fd
        bs = os.pread(fd, 512, 0)
        if bs[510:512] != b"\x55\xaa" or bs[82:90] != b"FAT32   ":
            raise SystemExit("not a FAT32 boot sector")
        self.bps, self.spc = struct.unpack_from("<HB", bs, 11)
        reserved, nfats = struct.unpack_from("<HB", bs, 14)
        total, fatsz = struct.unpack_from("<II", bs, 32)
        self.root, = struct.unpack_from("<I", bs, 44)
        self.fat_start = reserved * self.bps
        self.data_start = (reserved + nfats * fatsz) * self.bps
        # From the BPB: a raw device on macOS reports size 0 to lseek.
        self.nclusters = (total - reserved - nfats * fatsz) // self.spc

    def next_cluster(self, n: int) -> int:
        off = self.fat_start + n * 4
        sector = off - off % self.bps
        return struct.unpack_from("<I", os.pread(self.fd, self.bps, sector), off - sector)[0] & 0x0FFFFFFF

    def chain(self, n: int) -> list[int]:
        out = []
        while 2 <= n < 0x0FFFFFF8:
            if n >= self.nclusters + 2 or n in out:
                raise SystemExit(f"root directory chain is broken at cluster {n}")
            out.append(n)
            n = self.next_cluster(n)
        return out

    def cluster_offset(self, n: int) -> int:
        return self.data_start + (n - 2) * self.spc * self.bps


def lfn_chars(e: bytes) -> str:
    raw = e[1:11] + e[14:26] + e[28:32]
    return raw.decode("utf-16-le", "replace").split("\x00")[0].replace("￿", "")


def find(fs: Fat32, name: str) -> list[tuple[int, list[int], int]]:
    """Root entries named `name` (case-insensitive): (8.3 offset, LFN offsets, start cluster)."""
    found, lfn, lfn_offs = [], {}, []
    for c in fs.chain(fs.root):
        base = fs.cluster_offset(c)
        data = os.pread(fs.fd, fs.spc * fs.bps, base)
        for i in range(0, len(data), ENTRY):
            e, off = data[i:i + ENTRY], base + i
            if e[0] == 0:
                return found
            if e[0] == DELETED:
                lfn, lfn_offs = {}, []
                continue
            if e[11] == LFN_ATTR:
                lfn[e[0] & 0x1F] = lfn_chars(e)
                lfn_offs.append(off)
                continue
            long_name = "".join(lfn[k] for k in sorted(lfn))
            short = (e[0:8].rstrip() + (b"." + e[8:11].rstrip() if e[8:11].strip() else b"")).decode("latin-1")
            if name.lower() in (long_name.lower(), short.lower()):
                hi, lo = struct.unpack_from("<H", e, 20)[0], struct.unpack_from("<H", e, 26)[0]
                found.append((off, lfn_offs, hi << 16 | lo))
            lfn, lfn_offs = {}, []
    return found


def mounted(dev: str) -> bool:
    node = os.path.basename(dev).removeprefix("r")
    return f"/dev/{node} " in subprocess.run(["mount"], capture_output=True, text=True).stdout


def write_sectors(fd: int, changes: dict[int, bytes]) -> None:
    for sector, data in sorted(changes.items()):
        os.pwrite(fd, data, sector)
    os.fsync(fd)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("device", help="raw partition, e.g. /dev/rdisk4s1")
    ap.add_argument("name", nargs="?", help="root entry to mark deleted, e.g. .rockbox")
    ap.add_argument("--write", metavar="BACKUP", help="really write; save the original sectors here first")
    ap.add_argument("--restore", metavar="BACKUP", help="write back sectors saved by --write")
    args = ap.parse_args()
    if mounted(args.device):
        raise SystemExit(f"{args.device} is mounted: diskutil unmount it first")
    writing = bool(args.write or args.restore)
    fd = os.open(args.device, os.O_RDWR if writing else os.O_RDONLY)
    fs = Fat32(fd)

    if args.restore:
        blob = open(args.restore, "rb").read()
        changes, i = {}, 0
        while i < len(blob):
            off, n = struct.unpack_from("<QI", blob, i)
            changes[off] = blob[i + 12:i + 12 + n]
            i += 12 + n
        write_sectors(fd, changes)
        print(f"restored {len(changes)} sector(s) from {args.restore}")
        return 0

    if not args.name:
        raise SystemExit("name the root entry to drop")
    hits = find(fs, args.name)
    if len(hits) != 1:
        raise SystemExit(f"expected exactly one root entry named {args.name!r}, found {len(hits)}")
    short_off, lfn_offs, start = hits[0]
    offsets = lfn_offs + [short_off]
    print(f"{args.name}: 8.3 entry at byte {short_off}, {len(lfn_offs)} long-name record(s), "
          f"start cluster {start}")
    for off in offsets:
        sector = off - off % fs.bps     # raw devices only read whole sectors
        print(f"  byte {off}: first byte {os.pread(fd, fs.bps, sector)[off - sector]:#04x} "
              f"-> {DELETED:#04x}")
    if not args.write:
        print("dry run: nothing written (add --write BACKUP)")
        return 0

    originals = {}
    for off in offsets:
        sector = off - off % fs.bps
        originals.setdefault(sector, os.pread(fd, fs.bps, sector))
    with open(args.write, "wb") as f:
        for sector, data in sorted(originals.items()):
            f.write(struct.pack("<QI", sector, len(data)) + data)
        f.flush()
        os.fsync(f.fileno())
    changed = {s: bytearray(d) for s, d in originals.items()}
    for off in offsets:
        sector = off - off % fs.bps
        changed[sector][off - sector] = DELETED
    write_sectors(fd, {s: bytes(d) for s, d in changed.items()})
    if find(fs, args.name):
        raise SystemExit("entry still there after writing; restore with --restore " + args.write)
    print(f"marked deleted; original sectors saved in {args.write}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
