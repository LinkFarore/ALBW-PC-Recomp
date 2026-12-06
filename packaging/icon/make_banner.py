#!/usr/bin/env python3
"""The README banner and GitHub social preview (original artwork, no game
images): the icon beside the project's name.  python3 make_banner.py"""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont, ImageFilter

HERE = Path(__file__).resolve().parent
FONT = HERE.parents[1] / "runtime/third_party/fonts/Roboto-Medium.ttf"


def banner(w: int, h: int, out: Path, subtitle: bool = True) -> None:
    img = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(img)
    for x in range(w):  # green to purple, dark
        t = x / w
        d.line([(x, 0), (x, h)], fill=(int(14 + 24 * t), int(34 - 14 * t), int(26 + 30 * t)))
    glow = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    ImageDraw.Draw(glow).ellipse([w * 0.05, -h * 0.4, w * 0.6, h * 1.4], fill=(80, 190, 120, 40))
    ImageDraw.Draw(glow).ellipse([w * 0.45, -h * 0.4, w * 1.05, h * 1.4], fill=(150, 90, 210, 40))
    img = Image.alpha_composite(img.convert("RGBA"), glow.filter(ImageFilter.GaussianBlur(h // 4)))
    icon = Image.open(HERE / "albw-512.png").convert("RGBA")
    size = int(h * 0.62)
    icon = icon.resize((size, size), Image.LANCZOS)
    x0 = int(h * 0.22)
    img.alpha_composite(icon, (x0, (h - size) // 2))
    d = ImageDraw.Draw(img)
    title = ImageFont.truetype(str(FONT), int(h * 0.22))
    small = ImageFont.truetype(str(FONT), int(h * 0.085))
    tx = x0 + size + int(h * 0.14)
    d.text((tx, h * (0.25 if subtitle else 0.36)), "ALBW PC Recomp", font=title, fill=(245, 238, 220))
    if subtitle:
        d.text((tx, h * 0.55), "A Link Between Worlds, recompiled for PC", font=small, fill=(236, 196, 92))
        d.text((tx, h * 0.68), "One screen · any resolution · controllers · texture packs", font=small,
               fill=(200, 205, 215))
    img.convert("RGB").save(out)


if __name__ == "__main__":
    docs = HERE.parents[1] / "docs/images"
    docs.mkdir(parents=True, exist_ok=True)
    banner(1600, 400, docs / "banner.png")
    banner(1280, 640, docs / "social-preview.png")  # GitHub: Settings > Social preview
