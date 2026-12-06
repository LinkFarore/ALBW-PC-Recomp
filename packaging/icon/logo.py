"""The ALBW PC Recomp mark (original artwork): Lorule's inverted Triforce and
Hyrule's upright one, sharing an edge.  Each small triangle is faceted (split at
its centre into three faces lit from the top left).

Used by make_icon.py and make_banner.py; `python3 logo.py` writes
docs/images/logo.svg.
"""
import math
from pathlib import Path

from PIL import Image, ImageDraw

R3 = math.sqrt(3)
GOLD = ((255, 229, 138), (244, 190, 52), (201, 134, 14))
PURPLE = ((210, 168, 255), (155, 77, 242), (95, 31, 176))
LIGHT = (-0.55, -0.83)

# The mark in its own units: two Triforces of side 1, 1.5 wide and sqrt(3)/2 high.
WIDTH, HEIGHT = 1.5, R3 / 2


def _up(x, y, a):
    return [(x + a / 2, y), (x, y + a * R3 / 2), (x + a, y + a * R3 / 2)]


def _down(x, y, a):
    return [(x, y), (x + a, y), (x + a / 2, y + a * R3 / 2)]


def triangles():
    """(points, palette) for the six small triangles, in mark units."""
    a, h = 0.5, 0.5 * R3 / 2
    purple = [_down(0, 0, a), _down(a, 0, a), _down(a / 2, h, a)]
    gold = [_up(0.5 + a / 2, 0, a), _up(0.5, h, a), _up(0.5 + a, h, a)]
    return [(t, PURPLE) for t in purple] + [(t, GOLD) for t in gold]


def facets(pts, palette, gap):
    """Three (polygon, colour) faces of one small triangle, shrunk by `gap`."""
    cx = sum(p[0] for p in pts) / 3
    cy = sum(p[1] for p in pts) / 3
    pts = [(cx + (x - cx) * gap, cy + (y - cy) * gap) for x, y in pts]
    faces = []
    for i in range(3):
        p, q = pts[i], pts[(i + 1) % 3]
        mx, my = (p[0] + q[0]) / 2 - cx, (p[1] + q[1]) / 2 - cy
        faces.append(((mx * LIGHT[0] + my * LIGHT[1]) / math.hypot(mx, my), [p, q, (cx, cy)]))
    faces.sort(key=lambda f: -f[0])
    return [(poly, colour) for colour, (_, poly) in zip(palette, faces)]


def draw(size, width_fraction=0.88, flat=False, gap=0.93, supersample=4):
    """The mark centred on a transparent square image of `size` pixels."""
    S = size * supersample
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    scale = S * width_fraction / WIDTH
    ox = (S - WIDTH * scale) / 2
    oy = (S - HEIGHT * scale) / 2
    for pts, pal in triangles():
        if flat:
            cx = sum(p[0] for p in pts) / 3
            cy = sum(p[1] for p in pts) / 3
            faces = [([(cx + (x - cx) * gap, cy + (y - cy) * gap) for x, y in pts], pal[1])]
        else:
            faces = facets(pts, pal, gap)
        for poly, colour in faces:
            d.polygon([(ox + x * scale, oy + y * scale) for x, y in poly], fill=colour)
    return img.resize((size, size), Image.LANCZOS)


def svg(size=512, width_fraction=0.88, gap=0.93):
    scale = size * width_fraction / WIDTH
    ox = (size - WIDTH * scale) / 2
    oy = (size - HEIGHT * scale) / 2
    polys = []
    for pts, pal in triangles():
        for poly, colour in facets(pts, pal, gap):
            p = " ".join(f"{ox + x * scale:.2f},{oy + y * scale:.2f}" for x, y in poly)
            polys.append(f'<polygon points="{p}" fill="#{colour[0]:02X}{colour[1]:02X}{colour[2]:02X}"/>')
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {size} {size}" width="{size}" '
            f'height="{size}">{"".join(polys)}</svg>\n')


if __name__ == "__main__":
    out = Path(__file__).resolve().parents[2] / "docs/images/logo.svg"
    out.write_text(svg())
    print(out)
