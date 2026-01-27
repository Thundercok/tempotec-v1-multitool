#!/usr/bin/env python3
"""Converts raw RGB565 screens from tests/render_ui.c to PNG.

    python3 tests/raw_to_png.py 240 320 file.raw [more.raw ...]

Writes file.png next to each input. Needs Pillow (host test tool only).
"""
import struct
import sys

from PIL import Image


def convert(path, w, h):
    data = open(path, "rb").read()
    if len(data) != w * h * 2:
        raise SystemExit(f"{path}: {len(data)} bytes, expected {w * h * 2}")
    img = Image.new("RGB", (w, h))
    px = img.load()
    for i, (v,) in enumerate(struct.iter_unpack("<H", data)):
        r = (v >> 11) & 0x1F
        g = (v >> 5) & 0x3F
        b = v & 0x1F
        px[i % w, i // w] = (r * 255 // 31, g * 255 // 63, b * 255 // 31)
    out = path[:-4] + ".png" if path.endswith(".raw") else path + ".png"
    img.save(out)
    return out


def main(argv):
    if len(argv) < 4:
        raise SystemExit(__doc__)
    w, h = int(argv[1]), int(argv[2])
    for p in argv[3:]:
        print(convert(p, w, h))


if __name__ == "__main__":
    main(sys.argv)
