#!/usr/bin/env python3
"""Measures the pictures of tests/render_ui.c against the player's own rules, so
the screens cannot drift apart again:

  title block   the same height, its line at y 35, a red mark after it
  info line     a hair line at y 55 on every screen that has one
  help bar      from y 294 to the end, a line on top
  margins       nothing but a row's bar, the scroll bar or a long list's letters left of x 12
                or right of x 228
  cards         the first at y 62, rows 6 below them
  rows          one-line rows 28 high, two-line rows 39, facts 22, a heading 16

  check_layout.py DIR      every NN-name.png in DIR; exit 1 when one breaks a rule
"""
import sys, glob, os
from PIL import Image

W, H, HELP = 240, 320, 294
# Screens drawn on purpose without the title block: Home, Now Playing, the start picture.
BG, INK, HAIR, RED, WELL = (240, 240, 232), (24, 20, 16), (200, 196, 184), (208, 56, 24), (232, 228, 216)


def near(a, b, d=10):
    return all(abs(x - y) <= d for x, y in zip(a, b))


def problems(im):
    px = im.load()
    out = []
    titled = near(px[2, 2], INK) and near(px[2, 33], INK) and near(px[236, 2], BG) and near(px[120, 35], INK)
    if not titled:
        return None
    # the info line: across the whole width, at 55, or not there at all
    for y in range(44, 70):
        if all(near(px[x, y], HAIR) for x in range(0, W, 7)) and y != 55:
            out.append(f"a full line at y {y}, not 55")
    # the bottom bar begins at 294
    if not (near(px[4, HELP], HAIR) or near(px[4, HELP], INK) or near(px[2, HELP], RED)):
        out.append(f"no help bar at y {HELP}")
    # margins: rows whose left edge is ground must keep 0..11 and 229..233 free
    left, right = set(), set()
    for y in range(57, HELP):
        if not near(px[0, y], BG):
            continue                       # a marked row, a pop-up, the mini bar, a reel
        for x in range(1, 12):
            if not near(px[x, y], BG, 14):
                left.add((x, y))
        for x in range(229, 234):
            if not near(px[x, y], BG, 14) and not near(px[238, y], RED):     # the letter you are at, in a long list
                right.add((x, y))
    if left:
        x, y = min(left)
        out.append(f"{len(left)} px left of the margin, first at {x},{y}")
    if right:
        x, y = max(right)
        out.append(f"{len(right)} px right of the margin, first at {x},{y}")
    # cards: an outline from x 12 to 227, 6 below what is over them
    cards, y = [], 57
    while y < HELP:
        e = y
        while e < HELP and near(px[12, e], HAIR) and (e == y or near(px[227, e], HAIR)):
            e += 1
        if e - y > 12:
            cards.append((y, e - 1))
        y = max(e, y + 1)
    if cards and cards[0][0] < 80 and cards[0][0] != 62:
        out.append(f"the first card at y {cards[0][0]}, not 62")
    # rows: single lines across the page; a row, a heading (16) and a row, or a card between two
    lines = [y for y in range(55, HELP) if all(near(px[x, y], HAIR) for x in range(14, 218, 6))]
    lines = [y for y in lines if y - 1 not in lines and y + 1 not in lines
             and not any(a <= y <= b for a, b in cards)]
    for a, b in zip(lines, lines[1:]):
        if b - a <= 45 and b - a not in OK_GAPS and not any(a < c < b for c, _ in cards):
            out.append(f"a row {b - a} high, from y {a}")
    for a, b in cards:
        nxt = [y for y in lines if y > b]
        if nxt and nxt[0] - b <= 45 and nxt[0] - b - 6 not in OK_GAPS:
            out.append(f"the row under the card ends {nxt[0] - b} below it, not 6 and a row")
    # the marked row is one of the known heights
    y = 56
    while y < HELP:
        if near(px[2, y], RED) and near(px[8, y], INK):
            e = y
            while e < HELP and near(px[2, e], RED) and near(px[8, e], INK):
                e += 1
            if e - y not in OK_BARS:
                out.append(f"a marked row {e - y} high at y {y}")
            y = e
        y += 1
    return out


BASE = (28, 39, 22)
OK_BARS = {27, 38, 63}                 # 63: the Profiler's own line about the thing in the frame
OK_GAPS = set(BASE) | {16 + b for b in BASE}


def main():
    bad = seen = 0
    for f in sorted(glob.glob(os.path.join(sys.argv[1], "*.png"))):
        if f.endswith("-slide.png"):         # taken on its way in
            continue
        p = problems(Image.open(f).convert("RGB"))
        if p is None:
            continue
        seen += 1
        for m in p:
            bad += 1
            print(f"FAIL layout: {os.path.basename(f)[:-4]}: {m}")
    print(f"layout: {seen} screens measured, {bad} broken rules")
    return 1 if bad or not seen else 0


if __name__ == "__main__":
    sys.exit(main())
