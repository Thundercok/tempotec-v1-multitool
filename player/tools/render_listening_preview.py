#!/usr/bin/env python3
"""Render the V1 music screens using a temporary, silent music library.

Usage: python3 tools/render_listening_preview.py /absolute/output/folder
Requires a host C compiler, make, ffmpeg and Pillow.
"""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

from PIL import Image, ImageDraw, ImageFont


def screen(path):
    data = path.read_bytes()
    if len(data) != 240 * 320 * 2:
        raise ValueError(f"Unexpected frame size: {path}")
    pixels = []
    for (v,) in struct.iter_unpack("<H", data):
        pixels.append(((v >> 11) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31))
    img = Image.new("RGB", (240, 320))
    img.putdata(pixels)
    return img


def make_sheet(frames, out, labels, filename):
    sheet = Image.new("RGB", (1550, 1460), "#e7e4df")
    draw = ImageDraw.Draw(sheet)
    try:
        font = ImageFont.truetype("/System/Library/Fonts/Supplemental/Arial.ttf", 24)
    except OSError:
        font = ImageFont.load_default()
    for i, (name, label) in enumerate(labels):
        img = screen(frames / f"{name}.raw")
        img.save(out / f"{name}.png")
        x, y = 20 + (i % 3) * 510, 16 + (i // 3) * 720
        draw.text((x, y), label, fill="#302e2b", font=font)
        sheet.paste(img.resize((480, 640), Image.Resampling.NEAREST), (x, y + 36))
    sheet.save(out / filename)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    player = Path(__file__).resolve().parents[1]
    with tempfile.TemporaryDirectory(prefix="v1-listening-") as temp:
        tmp = Path(temp)
        card, settings, frames = tmp / "Card", tmp / "settings", tmp / "frames"
        settings.mkdir()
        frames.mkdir()
        albums = {
            ("Jazz", "Blue Hour"): ("Mira Lane", ["Blue Hour", "City Lights", "After the Rain", "Late Train",
                                                   "Glass Avenue", "Night Window", "First Light"]),
            ("Jazz", "Quiet Rooms"): ("Elliot Vale", ["Still Water", "Corner Table"]),
            ("Ambient", "Cloud Atlas"): ("North Field", ["Cloud Drift", "Soft Horizon"]),
        }
        for (genre, album), (artist, titles) in albums.items():
            folder = card / genre / album
            folder.mkdir(parents=True)
            for i, title in enumerate(titles, 1):
                target = folder / f"{i:02d} - {title}.flac"
                subprocess.run([
                    "ffmpeg", "-v", "error", "-f", "lavfi", "-i", "anullsrc=r=44100:cl=stereo",
                    "-t", "45", "-metadata", f"artist={artist}", "-metadata", f"album={album}",
                    "-metadata", f"title={title}", "-metadata", f"genre={genre}",
                    "-metadata", f"track={i}", "-y", str(target),
                ], check=True)
        binary = tmp / "preview"
        subprocess.run(["make", "-C", str(player), "preview-listening", f"PREVIEW_BIN={binary}"], check=True)
        subprocess.run([str(binary), str(card), str(settings), str(frames)], check=True)
        make_sheet(frames, out, [
            ("browse", "Danh sách / đường dẫn"),
            ("compact", "Danh sách gọn"),
            ("pinned", "Cài đặt đã ghim"),
            ("artists", "Thư viện nghệ sĩ"),
            ("resume", "Khôi phục bài đang nghe"),
            ("home", "Trang chủ"),
        ], "listening-ui.png")
        screen(frames / "now.raw").save(out / "now.png")
        make_sheet(frames, out, [
            ("focus", "Chế độ Focus"),
            ("controls", "Điều khiển nhanh"),
            ("queue", "Hàng đợi"),
            ("queue-menu", "Menu hàng đợi"),
            ("queue-move", "Di chuyển bài"),
            ("queue-clear", "Xác nhận xóa"),
        ], "overhaul-ui.png")
    print(out / "listening-ui.png")


if __name__ == "__main__":
    main()
