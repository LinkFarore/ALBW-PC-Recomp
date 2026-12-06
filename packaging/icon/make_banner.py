#!/usr/bin/env python3
"""The README banner and the GitHub social preview (original artwork, no game
images): the mark from logo.py with the project's name in Cinzel (SIL OFL,
fonts/).  python3 make_banner.py (needs Pillow)."""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

import logo

HERE = Path(__file__).resolve().parent
TITLE_FONT = HERE / "fonts/Cinzel-Bold.ttf"
TEXT_FONT = HERE.parents[1] / "runtime/third_party/fonts/Roboto-Medium.ttf"

INK = (246, 240, 226)
GOLD = (244, 190, 52)
DIM = (196, 190, 214)


def background(w: int, h: int) -> Image.Image:
    img = Image.new("RGBA", (w, h), (15, 12, 22, 255))
    d = ImageDraw.Draw(img)
    for y in range(h):
        t = y / h
        d.line([(0, y), (w, y)], fill=(int(20 - 8 * t), int(16 - 6 * t), int(30 - 10 * t), 255))
    glow = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    g = ImageDraw.Draw(glow)
    g.ellipse([-w * 0.1, -h * 0.5, w * 0.45, h * 1.5], fill=(155, 77, 242, 55))
    g.ellipse([w * 0.55, -h * 0.5, w * 1.1, h * 1.5], fill=(244, 190, 52, 35))
    return Image.alpha_composite(img, glow.filter(ImageFilter.GaussianBlur(min(w, h) // 3)))


def text_width(d: ImageDraw.ImageDraw, text: str, font: ImageFont.FreeTypeFont) -> int:
    return int(d.textlength(text, font=font))


def banner(w: int, h: int, out: Path) -> None:
    """Wide: the mark on the left, the name and tagline beside it."""
    img = background(w, h)
    mark_size = int(h * 0.9)
    mark = logo.draw(mark_size, width_fraction=0.92)
    mx = int(h * 0.12)
    img.alpha_composite(mark, (mx, (h - mark_size) // 2))
    d = ImageDraw.Draw(img)
    title = ImageFont.truetype(str(TITLE_FONT), int(h * 0.2))
    sub = ImageFont.truetype(str(TEXT_FONT), int(h * 0.075))
    tx = mx + mark_size + int(h * 0.06)
    d.text((tx, h * 0.25), "ALBW PC Recomp", font=title, fill=INK)
    d.text((tx, h * 0.57), "A Link Between Worlds, recompiled for PC", font=sub, fill=GOLD)
    d.text((tx, h * 0.70), "One screen · widescreen · any resolution · controllers · texture packs",
           font=sub, fill=DIM)
    img.convert("RGB").save(out)


def social(w: int, h: int, out: Path) -> None:
    """GitHub's link preview (1280x640): the mark above the name, centred."""
    img = background(w, h)
    mark_size = int(h * 0.62)
    mark = logo.draw(mark_size, width_fraction=0.92)
    img.alpha_composite(mark, ((w - mark_size) // 2, 0))
    d = ImageDraw.Draw(img)
    title = ImageFont.truetype(str(TITLE_FONT), int(h * 0.13))
    sub = ImageFont.truetype(str(TEXT_FONT), int(h * 0.05))
    for text, font, colour, y in (("ALBW PC Recomp", title, INK, 0.56),
                                  ("A Link Between Worlds, recompiled for PC", sub, GOLD, 0.76),
                                  ("One screen · widescreen · any resolution", sub, DIM, 0.85)):
        d.text(((w - text_width(d, text, font)) / 2, h * y), text, font=font, fill=colour)
    img.convert("RGB").save(out)


if __name__ == "__main__":
    docs = HERE.parents[1] / "docs/images"
    docs.mkdir(parents=True, exist_ok=True)
    banner(1600, 400, docs / "banner.png")
    social(1280, 640, docs / "social-preview.png")  # GitHub: Settings > Social preview
    print("banner.png, social-preview.png")
