#!/usr/bin/env python3
"""Turns the player's bitmap fonts (BDF) into C tables.

    python3 tools/gen_font.py BDF_DIR > src/font_data.c

BDF_DIR is Rockbox's fonts/ folder (work/rockbox/fonts). The Reload theme
uses Galmuri, the pixel font of the theme prototype (prototype/src/components/
V1CanvasScreen.tsx), at its native sizes so it stays sharp:

- 16-Galmuri11-Bold.bdf: titles and the format readout.
- 16-Galmuri11.bdf: list rows; Vietnamese, kana, Hangul, common Han.
- 12-Galmuri9.bdf: second lines, times, labels.
- 10-Galmuri7.bdf: tiny tags (Latin only).
  Galmuri: (c) Lee Minseo, SIL Open Font License 1.1.
- 18-Fixed.bdf: last fallback for characters Galmuri lacks. Public domain.

A face that lacks a character draws it from its fallback face.

Galmuri11 Bold has no Vietnamese. Those letters (and the other accented Latin
ones it lacks) are put together here: the bold base letter, plus the marks of
the regular letter made one pixel wider.

Glyphs are 1 bit per pixel, trimmed to their box, rows padded to a byte, so
the text is as sharp as in Rockbox. Output is committed, so the device build
needs neither Python nor the fonts.
"""
import sys
import unicodedata

LATIN = set(range(0x20, 0x250)) | set(range(0x1E00, 0x1F00)) | set(range(0x2000, 0x2070))

# (C name, file, code points to keep or None for all, fallback face or None)
FACES = [
    ("font_f18", "18-Fixed.bdf", None, None),
    ("font_g11", "16-Galmuri11.bdf", None, "font_f18"),
    ("font_g11b", "16-Galmuri11-Bold.bdf", None, "font_g11"),
    ("font_g9", "12-Galmuri9.bdf", None, "font_g11"),
    ("font_g7", "10-Galmuri7.bdf", LATIN, "font_g9"),
]


def parse_bdf(path, keep):
    ascent = descent = 0
    glyphs = {}
    with open(path, encoding="latin-1") as f:
        lines = iter(f.read().splitlines())
    for line in lines:
        if line.startswith("FONT_ASCENT"):
            ascent = int(line.split()[1])
        elif line.startswith("FONT_DESCENT"):
            descent = int(line.split()[1])
        elif line.startswith("STARTCHAR"):
            enc, adv, bbx, rows = -1, 0, (0, 0, 0, 0), []
            for line in lines:
                if line.startswith("ENCODING"):
                    enc = int(line.split()[1])
                elif line.startswith("DWIDTH"):
                    adv = int(line.split()[1])
                elif line.startswith("BBX"):
                    bbx = tuple(int(v) for v in line.split()[1:5])
                elif line == "BITMAP":
                    for line in lines:
                        if line == "ENDCHAR":
                            break
                        rows.append(line.strip())
                    break
            if enc < 0 or (keep is not None and enc not in keep):
                continue
            glyphs[enc] = (adv, bbx, rows)
    return ascent, descent, glyphs


def pixels(glyph):
    """The set pixels of a glyph as (x, y), y up from the baseline."""
    _, (w, h, xoff, yoff), rows = glyph
    out = set()
    for r, row in enumerate(rows[:h]):
        v, bits = (int(row, 16) if row else 0), len(row) * 4
        out |= {(xoff + x, yoff + h - 1 - r) for x in range(w) if v >> (bits - 1 - x) & 1}
    return out


def from_pixels(adv, px):
    x0, x1 = min(x for x, _ in px), max(x for x, _ in px)
    y0, y1 = min(y for _, y in px), max(y for _, y in px)
    w, h = x1 - x0 + 1, y1 - y0 + 1
    nb = (w + 7) // 8
    rows = []
    for y in range(y1, y0 - 1, -1):
        v = sum(1 << (nb * 8 - 1 - x) for x in range(w) if (x0 + x, y) in px)
        rows.append("%0*X" % (nb * 2, v))
    return adv, (w, h, x0, y0), rows


def base_letter(cp):
    """The letter without its marks; the same code point when it has none."""
    if cp in (0x110, 0x111):                  # D and d with a stroke
        return 0x44 if cp == 0x110 else 0x64
    while True:
        d = unicodedata.decomposition(chr(cp))
        if not d or d.startswith("<"):
            return cp
        cp = int(d.split()[0], 16)


def bold_letter(cp, regular, bold):
    b = base_letter(cp)
    if b != cp and b in bold and b in regular:
        letter, plain, heavy = pixels(regular[cp]), pixels(regular[b]), pixels(bold[b])
        if cp == 0x110:
            return from_pixels(bold[b][0] + 1, {(x + 1, y) for x, y in heavy} | {(x, 5) for x in range(6)})
        lost, right = plain - letter, max(x for x, _ in plain)
        if b in (0x69, 0x6A) and lost:        # the dot of i and j gives way to the mark
            heavy = {(x, y) for x, y in heavy if y < 8}
            lost = set()
        if len(lost) <= 2:
            shift = round((min(x for x, _ in pixels(bold[b])) + max(x for x, _ in pixels(bold[b]))
                           - min(x for x, _ in plain) - right - 1) / 2)
            heavy_right = max(x for x, _ in pixels(bold[b]))
            px = set(heavy)
            for x, y in letter - plain:
                if x >= right and y >= 0 and cp != 0x111:
                    px.add((heavy_right + x - right, y))     # a horn stays at the edge
                else:
                    px.add((x + shift, y))
                    if cp != 0x111:
                        px.add((x + shift + 1, y))
            adv = bold[b][0] + max(0, regular[cp][0] - regular[b][0])
            return from_pixels(max(adv, max(x for x, _ in px) + 1), px)
    px = pixels(regular[cp])                  # no base to build on: struck twice
    return from_pixels(regular[cp][0] + 1, px | {(x + 1, y) for x, y in px}) if px else None


def add_bold_latin(bold, regular):
    for cp in [*range(0x100, 0x250), *range(0x1E00, 0x1F00)]:
        if cp not in bold and cp in regular:
            glyph = bold_letter(cp, regular, bold)
            if glyph:
                bold[cp] = glyph


def main(argv):
    if len(argv) != 2:
        raise SystemExit(__doc__)
    bdir = argv[1]
    out = ["/* Generated by tools/gen_font.py from BDF fonts. Do not edit. */",
           '#include "font_data.h"', ""]
    f18_cps = set()
    for name, file, keep, fb in FACES:
        ascent, descent, glyphs = parse_bdf(f"{bdir}/{file}", keep)
        if name == "font_f18":
            f18_cps = set(glyphs)
        if name == "font_g11":
            regular = glyphs
        elif name == "font_g11b":
            add_bold_latin(glyphs, regular)
        data = bytearray()
        table = []
        for cp in sorted(glyphs):
            adv, (w, h, xoff, yoff), rows = glyphs[cp]
            off = len(data)
            rb = (w + 7) // 8
            for r in rows[:h]:
                v = int(r, 16) if r else 0
                nbytes = len(r) // 2
                data += v.to_bytes(max(nbytes, 1), "big")[:rb].ljust(rb, b"\0")
            # yoff in the table: from the baseline to the top row (negative = up).
            table.append((cp, adv, xoff, -(yoff + h), w, h, off))
        out.append(f"static const uint8_t {name}_bits[{max(1, len(data))}] = {{")
        for i in range(0, len(data), 32):
            out.append(",".join(str(b) for b in data[i:i + 32]) + ",")
        out.append("};")
        out.append(f"static const font_glyph_t {name}_glyphs[{len(table)}] = {{")
        for i in range(0, len(table), 4):
            out.append("".join("{%d,%d,%d,%d,%d,%d,%d}," % g for g in table[i:i + 4]))
        out.append("};")
        out.append(f"const font_t {name} = {{{ascent}, {descent}, {len(table)}, "
                   f"{name}_glyphs, {name}_bits, {'&' + fb if fb else 'NULL'}}};")
        out.append("")
    # (base, mark) -> composed, for decomposed (macOS) names.
    pairs = []
    for cp in sorted(f18_cps):
        if cp > 0x2FFF:
            continue
        d = unicodedata.decomposition(chr(cp))
        if not d or d.startswith("<"):
            continue
        parts = [int(p, 16) for p in d.split()]
        if len(parts) == 2 and unicodedata.combining(chr(parts[1])):
            pairs.append((parts[0], parts[1], cp))
    pairs.sort()
    out.append(f"const font_pair_t font_pairs[{len(pairs)}] = {{")
    for i in range(0, len(pairs), 4):
        out.append("".join("{0x%X,0x%X,0x%X}," % p for p in pairs[i:i + 4]))
    out.append("};")
    out.append(f"const int font_npairs = {len(pairs)};")
    print("\n".join(out))


if __name__ == "__main__":
    main(sys.argv)
