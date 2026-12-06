#!/usr/bin/env python3
"""Generate programmer-art assets: data/font.png (tile font) and the HBC icon."""
import os
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONT_PATHS = [
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf",
    "/usr/share/fonts/truetype/liberation/LiberationMono-Bold.ttf",
]
BOLD_SANS = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"


def find_font(paths):
    for p in paths:
        if os.path.exists(p):
            return p
    raise SystemExit("no font found")


def make_font():
    # 96 glyphs (ASCII 32..127), 16 per row, 20x32 cells -> 320x192 texture.
    tw, th = 20, 32
    img = Image.new("RGBA", (16 * tw, 6 * th), (0, 0, 0, 0))
    f = ImageFont.truetype(find_font(FONT_PATHS), 28)
    ascent, descent = f.getmetrics()
    for i in range(96):
        ch = chr(32 + i)
        cx, cy = (i % 16) * tw, (i // 16) * th
        # render each glyph in its own cell-sized image so nothing bleeds
        # into neighbouring tiles (keep a 1px transparent border)
        cell = Image.new("RGBA", (tw, th), (0, 0, 0, 0))
        cd = ImageDraw.Draw(cell)
        bbox = cd.textbbox((0, 0), ch, font=f)
        w = bbox[2] - bbox[0]
        cd.text(((tw - w) / 2 - bbox[0], (th - (ascent + descent)) / 2 + 1), ch, font=f, fill=(255, 255, 255, 255))
        for x in range(tw):
            cell.putpixel((x, 0), (0, 0, 0, 0)); cell.putpixel((x, th - 1), (0, 0, 0, 0))
        for y in range(th):
            cell.putpixel((0, y), (0, 0, 0, 0)); cell.putpixel((tw - 1, y), (0, 0, 0, 0))
        img.paste(cell, (cx, cy))
    img.save(os.path.join(ROOT, "data", "font.png"))


def make_icon():
    w, h = 128, 48
    img = Image.new("RGBA", (w, h))
    d = ImageDraw.Draw(img)
    for y in range(h):  # sunset -> sea gradient
        t = y / (h - 1)
        if y < 26:
            c = (int(30 + 200 * t * 1.6), int(30 + 80 * t), int(80 - 20 * t))
        else:
            c = (20, int(90 - 40 * t), int(140 - 50 * t))
        d.line([(0, y), (w, y)], fill=c + (255,))
    # little kraken
    d.ellipse([86, 8, 120, 40], fill=(150, 40, 120, 255))
    d.ellipse([92, 20, 101, 29], fill=(255, 255, 255, 255))
    d.ellipse([105, 20, 114, 29], fill=(255, 255, 255, 255))
    d.ellipse([95, 23, 99, 27], fill=(0, 0, 0, 255))
    d.ellipse([108, 23, 112, 27], fill=(0, 0, 0, 255))
    for x in (84, 96, 110, 122):
        d.line([(x, 34), (x - 4, 46)], fill=(150, 40, 120, 255), width=4)
    # crosshair
    d.ellipse([97, 15, 117, 35], outline=(255, 230, 60, 255), width=2)
    f = ImageFont.truetype(BOLD_SANS, 17)
    for dx, dy in ((1, 1), (2, 2)):
        d.text((4 + dx, 4 + dy), "BOSS", font=f, fill=(0, 0, 0, 255))
        d.text((4 + dx, 24 + dy), "RUSH", font=f, fill=(0, 0, 0, 255))
    d.text((4, 4), "BOSS", font=f, fill=(255, 230, 60, 255))
    d.text((4, 24), "RUSH", font=f, fill=(255, 255, 255, 255))
    d.rectangle([0, 0, w - 1, h - 1], outline=(255, 255, 255, 255))
    img.save(os.path.join(ROOT, "sd", "apps", "bossrush", "icon.png"))


if __name__ == "__main__":
    make_font()
    make_icon()
    print("assets written")
