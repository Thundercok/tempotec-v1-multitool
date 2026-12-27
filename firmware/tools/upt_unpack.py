#!/usr/bin/env python3
"""Unpack a HiBy OS `.upt` update (ISO 9660) into whole images, checking every MD5.

Layout observed in TempoTec V1 firmware 1.2 (see docs/firmware.md):

    ota_config.in                      current_version=N
    ota_vN/ota_update.in               img_type/img_name/img_size/img_md5 blocks
    ota_vN/ota_md5_<name>.<md5>        one MD5 per 512 KiB chunk, in order
    ota_vN/<name>.<NNNN>.<prev md5>    the chunks; the suffix is the previous
                                       chunk's MD5 (chunk 0: the whole image's)

Run with `python3 -I` because the input is untrusted. Requires `bsdtar` (macOS ships it; apt install libarchive-tools).
"""
from __future__ import annotations

import argparse
import hashlib
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


# Where to get each external tool, for the message when it is missing.
TOOL_HINTS = {
    "bsdtar": "apt install libarchive-tools; macOS ships it",
    "unsquashfs": "apt install squashfs-tools; brew install squashfs",
    "mksquashfs": "apt install squashfs-tools; brew install squashfs",
    "xorriso": "apt install xorriso; brew install xorriso",
}


def fail(prog: str, msg: str) -> None:
    """One line on stderr and exit 2: these tools are run by hand, so no traceback."""
    print(f"{prog}: {msg}", file=sys.stderr)
    sys.exit(2)


def check_inputs(prog: str, upt: Path, tools: list[str]) -> None:
    if not upt.is_file():
        fail(prog, f"{upt}: no such file")
    missing = [t for t in tools if not shutil.which(t)]
    if missing:
        hints = "; ".join(dict.fromkeys(TOOL_HINTS[t] for t in missing))
        fail(prog, f"{', '.join(missing)} not found ({hints})")


def md5(data: bytes) -> str:
    return hashlib.md5(data).hexdigest()


def parse_update_in(text: str) -> list[dict[str, str]]:
    """Split ota_update.in into one dict per `img_type=` block."""
    images: list[dict[str, str]] = []
    for line in text.splitlines():
        if "=" not in line:
            continue
        key, value = line.strip().split("=", 1)
        if key == "img_type":
            images.append({})
        if images:
            images[-1][key] = value
    return images


def unpack(upt: Path, out: Path) -> list[Path]:
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        iso = Path(tmp)
        if subprocess.run(["bsdtar", "-xf", str(upt), "-C", str(iso)]).returncode != 0:
            raise SystemExit(f"{upt}: not a HiBy .upt (bsdtar could not read it)")
        # ISO entries extract read-only (r-x dirs); make them removable for cleanup.
        for p in [iso, *iso.rglob("*")]:         # the package's files are read-only
            p.chmod(p.stat().st_mode | 0o200)
        config = iso / "ota_config.in"
        if not config.is_file() or "=" not in config.read_text():
            raise SystemExit(f"{upt}: not a HiBy .upt (no ota_config.in)")
        version = config.read_text().split("=", 1)[1].strip()
        if not re.fullmatch(r"\d{1,6}", version):
            raise SystemExit(f"{upt}: unsafe current_version {version!r} in ota_config.in")
        ota = iso / f"ota_v{version}"
        written = []
        try:
            for img in parse_update_in((ota / "ota_update.in").read_text()):
                name, want_md5, size = img["img_name"], img["img_md5"], int(img["img_size"])
                # The .upt picks the file name: keep it a plain name inside `out`.
                if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,63}", name) or \
                        not re.fullmatch(r"[0-9a-f]{32}", want_md5):
                    raise SystemExit(f"{upt}: unsafe img_name/img_md5 in ota_update.in: {name!r}")
                chunk_md5s = (ota / f"ota_md5_{name}.{want_md5}").read_text().split()
                # Hash chain: chunk i's file name carries the MD5 of chunk i-1
                # (chunk 0 carries the whole image's MD5); the list holds each chunk's own MD5.
                data = bytearray()
                prev = want_md5
                for i, cmd5 in enumerate(chunk_md5s):
                    chunk = (ota / f"{name}.{i:04d}.{prev}").read_bytes()
                    if md5(chunk) != cmd5:
                        raise SystemExit(f"{name} chunk {i}: MD5 mismatch")
                    data += chunk
                    prev = cmd5
                if len(data) != size or md5(bytes(data)) != want_md5:
                    raise SystemExit(f"{name}: size/MD5 mismatch ({len(data)} vs {size})")
                dest = out / name
                dest.write_bytes(data)
                written.append(dest)
                print(f"{name}: {len(chunk_md5s)} chunks, {size} bytes, md5 {want_md5} OK")
        except FileNotFoundError as e:
            raise SystemExit(f"{upt}: damaged .upt ({Path(e.filename).name} is missing)") from None
        except KeyError as e:
            raise SystemExit(f"{upt}: damaged .upt (ota_update.in has no {e})") from None
        return written


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("upt", type=Path)
    ap.add_argument("out", type=Path, help="directory for the reassembled images")
    args = ap.parse_args()
    check_inputs("upt_unpack", args.upt, ["bsdtar"])
    unpack(args.upt, args.out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
