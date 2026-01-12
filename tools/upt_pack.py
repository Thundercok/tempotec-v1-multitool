#!/usr/bin/env python3
"""Build a modified HiBy OS `.upt` from a stock one (TempoTec V1).

The stock rootfs is dumped with `unsquashfs -pf` (a pseudo file that keeps
owners, modes, setuid bits and file data without needing root), patched, and
rebuilt with the stock mksquashfs parameters. Rebuilding firmware 1.2 without
patches reproduces its rootfs byte for byte.

The kernel is copied unchanged. Both images are packed because the updater
writes them to the inactive A/B slot together (see docs/firmware.md).

Needs: squashfs-tools >= 4.6 (`brew install squashfs`), xorriso, bsdtar.
Run with `python3 -I` because the input is untrusted.
"""
from __future__ import annotations

import argparse
import hashlib
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from upt_unpack import unpack  # noqa: E402

CHUNK = 512 * 1024
SQUASHFS_COMP = {1: "gzip", 2: "lzma", 3: "lzo", 4: "xz", 5: "lz4", 6: "zstd"}

# Each patch is a same-length byte replacement in the `unsquashfs -pf` dump
# (header lines and file data together), so its data offsets stay valid. The
# old bytes must occur exactly once in the whole dump.
PATCHES = {
    # rcS only runs S??* scripts, so this starts ADB at boot.
    "enable-adb": (b"\netc/init.d/T90adb R ", b"\netc/init.d/S90adb R "),
    # set_functions.json is the player's per-model menu list. The V1 hides
    # System settings > "USB device mode" (Storage / Audio / Dock); Dock runs
    # /usr/bin/adbon, which gives a switch to ADB from the UI.
    "usb-mode-menu": (b'{"usb_mode":0}', b'{"usb_mode":1}'),
}


def md5(data: bytes) -> str:
    return hashlib.md5(data).hexdigest()


def squashfs_params(img: Path) -> list[str]:
    """mksquashfs options that reproduce the stock superblock."""
    sb = img.read_bytes()[:96]
    magic, _inodes, mkfs_time, block_size = struct.unpack_from("<IIII", sb, 0)
    comp_id = struct.unpack_from("<H", sb, 20)[0]
    if magic != 0x73717368:
        raise SystemExit(f"{img}: not a squashfs image")
    return ["-comp", SQUASHFS_COMP[comp_id], "-b", str(block_size),
            "-no-tailends", "-mkfs-time", str(mkfs_time)]


def patch_pseudo(pseudo: bytes, old: bytes, new: bytes) -> bytes:
    """Replace one unique byte string in an `unsquashfs -pf` dump."""
    if len(old) != len(new):
        raise ValueError("patches must keep the length")
    if (n := pseudo.count(old)) != 1:
        raise SystemExit(f"expected {old!r} exactly once in the rootfs dump, found {n}")
    return pseudo.replace(old, new, 1)


def rebuild_rootfs(stock: Path, out: Path, patches: list[str], work: Path) -> None:
    pseudo_path = work / "rootfs.pseudo"
    subprocess.run(["unsquashfs", "-pf", str(pseudo_path), str(stock)],
                   check=True, capture_output=True)
    pseudo = pseudo_path.read_bytes()
    for name in patches:
        pseudo = patch_pseudo(pseudo, *PATCHES[name])
    pseudo_path.write_bytes(pseudo)
    subprocess.run(["mksquashfs", "-", str(out), "-pf", str(pseudo_path), "-noappend",
                    "-quiet", "-no-progress", *squashfs_params(stock)],
                   check=True, capture_output=True)


def write_chunks(ota: Path, name: str, data: bytes) -> list[str]:
    """Split `data` into CHUNK-sized files in `ota` and return each chunk's MD5.

    Must produce the layout tools/upt_unpack.py reads:
    `<name>.<NNNN>.<suffix>`, where the suffix of chunk 0 is md5(data) and the
    suffix of chunk i (i >= 1) is the MD5 of chunk i-1.
    """
    chunk_md5s: list[str] = []
    prev = md5(data)
    for i, start in enumerate(range(0, len(data), CHUNK)):
        chunk = data[start:start + CHUNK]
        (ota / f"{name}.{i:04d}.{prev}").write_bytes(chunk)
        prev = md5(chunk)
        chunk_md5s.append(prev)
    return chunk_md5s


def stock_extras(upt: Path) -> dict[str, bytes]:
    """Files in the stock ota_v0/ that build_upt does not generate itself.

    Firmware 1.3 added ota_v0/ota_compatibility.in. Nothing in the main rootfs
    reads it, but the updater that runs may be a separate recovery OS, so every
    such file is carried over byte for byte.
    """
    names = subprocess.run(["bsdtar", "-tf", str(upt)], check=True,
                           capture_output=True, text=True).stdout.split()
    generated = re.compile(r"ota_v0/(ota_update\.in|ota_v0\.ok|ota_md5_.+|.+\.\d{4}\.[0-9a-f]{32})$")
    extras = {}
    for name in names:
        if name.startswith("ota_v0/") and name != "ota_v0/" and not generated.match(name):
            extras[name.removeprefix("ota_v0/")] = subprocess.run(
                ["bsdtar", "-xOf", str(upt), name], check=True, capture_output=True).stdout
    return extras


def build_upt(images: dict[str, tuple[str, bytes]], out: Path, work: Path,
              extras: dict[str, bytes] | None = None) -> None:
    """images: img_type -> (img_name, data); extras: other ota_v0/ files. Writes an ISO 9660 .upt."""
    root = work / "iso"
    ota = root / "ota_v0"
    ota.mkdir(parents=True)
    for name, data in (extras or {}).items():
        (ota / name).write_bytes(data)
    (root / "ota_config.in").write_text("current_version=0\n")
    update_in = "ota_version=0\n\n"
    for img_type, (name, data) in images.items():
        image_md5 = md5(data)
        chunk_md5s = write_chunks(ota, name, data)
        (ota / f"ota_md5_{name}.{image_md5}").write_text("".join(m + "\n" for m in chunk_md5s))
        update_in += (f"img_type={img_type}\nimg_name={name}\n"
                      f"img_size={len(data)}\nimg_md5={image_md5}\n\n")
    (ota / "ota_update.in").write_text(update_in)
    (ota / "ota_v0.ok").write_text("\n")
    # Stock was made by genisoimage with Rock Ridge (-r) and Joliet (-J).
    subprocess.run(["xorriso", "-as", "mkisofs", "-r", "-J", "-V", "CDROM", "-sysid", "LINUX",
                    "-quiet", "-o", str(out), str(root)], check=True)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("stock", type=Path, help="stock v1.upt")
    ap.add_argument("out", type=Path, help="output .upt")
    ap.add_argument("--patch", action="append", default=[], choices=sorted(PATCHES))
    args = ap.parse_args()

    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        stock_imgs = work / "stock"
        unpack(args.stock, stock_imgs)
        rootfs = work / "rootfs.squashfs"
        rebuild_rootfs(stock_imgs / "rootfs.squashfs", rootfs, args.patch, work)
        extras = stock_extras(args.stock)
        build_upt({
            "kernel": ("xImage", (stock_imgs / "xImage").read_bytes()),
            "rootfs": ("rootfs.squashfs", rootfs.read_bytes()),
        }, args.out, work, extras)
    out_md5 = md5(args.out.read_bytes())
    args.out.with_name(args.out.stem + "_md5.txt").write_text(f"{out_md5}  {args.out.name}\n")
    print(f"{args.out}: md5 {out_md5}, patches: {', '.join(args.patch) or 'none'}, "
          f"carried over: {', '.join(sorted(extras)) or 'none'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
