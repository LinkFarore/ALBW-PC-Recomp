#!/usr/bin/env python3
"""Draws the program's icon (original artwork): the mark from logo.py, Lorule's
and Hyrule's Triforces sharing an edge, on a dark rounded tile.  Small sizes
(16-32 px) use a flat version that stays readable.  Writes albw.ico (16-256 px)
and albw-512.png.  python3 make_icon.py (needs Pillow)."""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

import logo

HERE = Path(__file__).resolve().parent


def tile(size: int) -> Image.Image:
    S = size * 4
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, S - 1, S - 1], radius=int(S * 0.22), fill=255)
    bg = Image.new("RGBA", (S, S), (20, 16, 30, 255))
    d = ImageDraw.Draw(bg)
    for y in range(S):  # a little lighter at the top
        t = y / S
        d.line([(0, y), (S, y)], fill=(int(30 - 12 * t), int(24 - 10 * t), int(44 - 16 * t), 255))
    glow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    g = ImageDraw.Draw(glow)
    g.ellipse([-S * 0.1, S * 0.05, S * 0.7, S * 0.85], fill=(155, 77, 242, 70))
    g.ellipse([S * 0.35, S * 0.15, S * 1.1, S * 0.95], fill=(244, 190, 52, 60))
    bg = Image.alpha_composite(bg, glow.filter(ImageFilter.GaussianBlur(S // 6)))
    img.paste(bg, (0, 0), mask)
    return img.resize((size, size), Image.LANCZOS)


def icon(size: int) -> Image.Image:
    img = tile(size)
    small = size <= 32
    mark = logo.draw(size, width_fraction=0.9 if small else 0.82, flat=small, gap=0.9 if small else 0.93)
    img.alpha_composite(mark)
    return img


if __name__ == "__main__":
    icon(512).save(HERE / "albw-512.png")
    sizes = [16, 24, 32, 48, 64, 128, 256]
    images = [icon(s) for s in sizes]
    images[-1].save(HERE / "albw.ico", sizes=[(s, s) for s in sizes], append_images=images[:-1])
    print("albw.ico, albw-512.png")
