#!/usr/bin/env python3
"""Draws the program's icon (an original design): a rounded tile split
diagonally into a green and a purple world, with one gold widescreen frame
across both: two worlds, one screen.  Writes albw.ico (16-256 px) and
albw-512.png.  python3 make_icon.py (needs Pillow)."""
from PIL import Image, ImageDraw, ImageFilter

S = 1024  # drawn large, scaled down


def tile() -> Image.Image:
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    # The two worlds, split corner to corner.
    worlds = Image.new("RGBA", (S, S))
    d = ImageDraw.Draw(worlds)
    for y in range(S):  # soft vertical shading in each half
        t = y / S
        green = (int(40 + 30 * (1 - t)), int(120 + 50 * (1 - t)), int(70 + 20 * (1 - t)), 255)
        purple = (int(70 + 30 * (1 - t)), int(40 + 20 * (1 - t)), int(110 + 40 * (1 - t)), 255)
        for x0, x1, colour in ((0, S, green),):
            d.line([(x0, y), (x1, y)], fill=colour)
    purple_half = Image.new("RGBA", (S, S))
    pd = ImageDraw.Draw(purple_half)
    for y in range(S):
        t = y / S
        pd.line([(0, y), (S, y)], fill=(int(78 + 30 * (1 - t)), int(42 + 18 * (1 - t)), int(118 + 40 * (1 - t)), 255))
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).polygon([(S, 0), (S, S), (0, S)], fill=255)
    worlds.paste(purple_half, (0, 0), mask)
    # Rounded tile.
    round_mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(round_mask).rounded_rectangle([24, 24, S - 24, S - 24], radius=200, fill=255)
    img.paste(worlds, (0, 0), round_mask)
    d = ImageDraw.Draw(img)
    # The seam between the worlds: a thin light line.
    seam = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(seam).line([(S - 60, 60), (60, S - 60)], fill=(255, 245, 210, 110), width=10)
    img = Image.alpha_composite(img, Image.composite(seam, Image.new("RGBA", (S, S)), round_mask))
    d = ImageDraw.Draw(img)
    # One screen across both: a gold 16:9 frame with a dark glass.
    w, h = 640, 360
    x0, y0 = (S - w) // 2, (S - h) // 2
    shadow = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(shadow).rounded_rectangle([x0 - 10, y0 + 6, x0 + w + 10, y0 + h + 30], radius=48, fill=(0, 0, 0, 120))
    img = Image.alpha_composite(img, shadow.filter(ImageFilter.GaussianBlur(18)))
    d = ImageDraw.Draw(img)
    d.rounded_rectangle([x0, y0, x0 + w, y0 + h], radius=44, fill=(236, 196, 92, 255))
    d.rounded_rectangle([x0 + 30, y0 + 30, x0 + w - 30, y0 + h - 30], radius=24, fill=(18, 22, 30, 255))
    # The glass shows both worlds faintly, and a glint.
    glass = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glass)
    gd.polygon([(x0 + 30, y0 + 30), (x0 + w - 30, y0 + 30), (x0 + 30, y0 + h - 30)], fill=(60, 170, 100, 60))
    gd.polygon([(x0 + w - 30, y0 + 30), (x0 + w - 30, y0 + h - 30), (x0 + 30, y0 + h - 30)], fill=(120, 70, 170, 60))
    gd.polygon([(x0 + 70, y0 + h - 60), (x0 + 230, y0 + 60), (x0 + 290, y0 + 60), (x0 + 130, y0 + h - 60)],
               fill=(255, 255, 255, 40))
    clip = Image.new("L", (S, S), 0)
    ImageDraw.Draw(clip).rounded_rectangle([x0 + 30, y0 + 30, x0 + w - 30, y0 + h - 30], radius=24, fill=255)
    img = Image.alpha_composite(img, Image.composite(glass, Image.new("RGBA", (S, S)), clip))
    d = ImageDraw.Draw(img)
    # Outline of the tile.
    d.rounded_rectangle([24, 24, S - 24, S - 24], radius=200, outline=(236, 196, 92, 255), width=18)
    return img


if __name__ == "__main__":
    big = tile()
    big.resize((512, 512), Image.LANCZOS).save("albw-512.png")
    big.resize((256, 256), Image.LANCZOS).save(
        "albw.ico", sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
