#!/usr/bin/env python3
"""Writes the JPEG test pictures in this folder. Needs Pillow and ImageMagick
(`convert`) for the 4:4:0 one. The pictures are committed, so CI needs
neither; run this only to change them.

Every picture is the same pattern, which test_jpeg.c recomputes:
  R = x * 255 / (w - 1), G = y * 255 / (h - 1), B = (x + y) * 255 / (w + h - 2)
(integer division; grey pictures use G)."""
import os
import subprocess
import sys

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))


def pattern(w, h):
    im = Image.new("RGB", (w, h))
    px = im.load()
    for y in range(h):
        for x in range(w):
            px[x, y] = (x * 255 // (w - 1), y * 255 // (h - 1), (x + y) * 255 // (w + h - 2))
    return im


def save(name, w, h, grey=False, **kw):
    im = pattern(w, h)
    if grey:
        im = im.getchannel("G")
    im.save(os.path.join(HERE, name), quality=95, **kw)


def main():
    save("s444.jpg", 64, 48, subsampling=0)
    save("s422.jpg", 50, 30, subsampling=1)
    save("s420.jpg", 61, 37, subsampling=2)          # sizes that are not MCU multiples
    save("grey.jpg", 33, 17, grey=True)
    save("restart.jpg", 72, 40, subsampling=2, restart_marker_blocks=3)
    save("big444.jpg", 500, 500, subsampling=0)      # the shrink to 1/4
    save("progressive.jpg", 32, 32, progressive=True)
    save("progressive_rst.jpg", 61, 37, subsampling=2, progressive=True, restart_marker_blocks=3)
    save("progressive_grey.jpg", 33, 17, grey=True, progressive=True)
    # 4:4:0 (chroma halved vertically): Pillow cannot write it.
    src = os.path.join(HERE, "_src.png")
    pattern(40, 36).save(src)
    subprocess.run(["convert", src, "-quality", "95", "-sampling-factor", "1x2,1x1,1x1",
                    os.path.join(HERE, "s440.jpg")], check=True)
    os.remove(src)


if __name__ == "__main__":
    sys.exit(main())
