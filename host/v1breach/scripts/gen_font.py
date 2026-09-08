#!/usr/bin/env python3
"""Takes the Latin part of the player's pixel fonts for the takeover.

    python3 scripts/gen_font.py ../../player/src/font_data.c > Sources/BreachScene/FontData.swift

Galmuri 11, 11 Bold, 9 and 7: (c) Lee Minseo, SIL Open Font License 1.1.
Each face: ascent, descent, u16 count, then a glyph each (u16 code point, and
i8 advance, x offset, y offset, width, height), then all rows of all glyphs,
1 bit a pixel, padded to a byte. All little-endian, in base64.
"""
import base64
import re
import struct
import sys

KEEP = (set(range(0x20, 0x180)) | set(range(0x1A0, 0x1B1)) | set(range(0x1EA0, 0x1EFA))
        | set(range(0x2010, 0x2027)))
src = open(sys.argv[1], encoding="utf-8").read()
print("// Made by scripts/gen_font.py from player/src/font_data.c. Do not edit.")
print("// Galmuri: (c) Lee Minseo, SIL Open Font License 1.1.")
print("enum FontData {")
for face in ("g11", "g11b", "g9", "g7"):
    def body(name):
        m = re.search(r"font_%s_%s\[\d+\] = \{(.*?)\n\};" % (face, name), src, re.S)
        return m.group(1)
    bits = bytes(int(v, 0) for v in body("bits").replace("\n", "").split(",") if v.strip())
    asc, desc = re.search(r"const font_t font_%s = \{(\d+), (\d+)" % face, src).groups()
    table, rows = [], b""
    for g in re.findall(r"\{([^}]*)\}", body("glyphs")):
        cp, adv, x, y, w, h, off = (int(v, 0) for v in g.split(","))
        if cp in KEEP:
            table.append(struct.pack("<Hbbbbb", cp, adv, x, y, w, h))
            rows += bits[off:off + (w + 7) // 8 * h]
    blob = struct.pack("<BBH", int(asc), int(desc), len(table)) + b"".join(table) + rows
    print('    static let %s = "%s"' % (face, base64.b64encode(blob).decode()))
print("}")
