#!/usr/bin/env python3
"""Draws the setup wizard's two pictures (Inno Setup WizardImageFile / WizardSmallImageFile).

Run from the repository root:  python3 -I installer/wizard/make_images.py
Needs Pillow. Writes banner-<w>x<h>.png and corner-<n>.png next to this file, one per Windows
display scaling, at the sizes Inno Setup 6.6+ asks for. Colours are the website's default dark
look (grey, orange accent); the mark is AestraAssets/brand/aestra-mark.svg, drawn from its path.
"""
import os
import re
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
MARK = os.path.join(ROOT, "AestraAssets", "brand", "aestra-mark.svg")
FONTS = os.path.join(ROOT, "AestraAssets", "fonts", "Archivo")

GROUND = (0x17, 0x17, 0x17)
TEXT = (0xEC, 0xEC, 0xEC)
TEXT_2 = (0xCD, 0xCD, 0xCD)
ACCENT_TEXT = (0xFF, 0xAB, 0x7D)

# Inno Setup 6.6+ image areas at 100% to 200% scaling (topic_setup_wizardimagefile / ...smallimagefile).
BANNERS = [(202, 386), (269, 515), (336, 643), (403, 772), (430, 824)]
CORNERS = [58, 77, 97, 116, 124]
SS = 4  # supersampling for smooth edges


def mark_shapes():
    svg = open(MARK, encoding="utf-8").read()
    vb = [float(v) for v in re.search(r'viewBox="([^"]+)"', svg).group(1).split()]
    fill = re.search(r'fill="#([0-9A-Fa-f]{6})"', svg).group(1)
    d = re.search(r' d="([^"]+)"', svg).group(1)
    tokens = re.findall(r"[MCZ]|-?\d+(?:\.\d+)?", d)
    shapes, cur, pos, i = [], [], (0.0, 0.0), 0
    while i < len(tokens):
        t = tokens[i]
        if t == "M":
            if cur:
                shapes.append(cur)
            pos = (float(tokens[i + 1]), float(tokens[i + 2]))
            cur, i = [pos], i + 3
        elif t == "C":
            i += 1
            while i < len(tokens) and tokens[i] not in "MCZ":
                p1 = (float(tokens[i]), float(tokens[i + 1]))
                p2 = (float(tokens[i + 2]), float(tokens[i + 3]))
                p3 = (float(tokens[i + 4]), float(tokens[i + 5]))
                for k in range(1, 9):
                    s = k / 8
                    a = (1 - s) ** 3
                    b = 3 * (1 - s) ** 2 * s
                    c = 3 * (1 - s) * s * s
                    e = s ** 3
                    cur.append((a * pos[0] + b * p1[0] + c * p2[0] + e * p3[0],
                                a * pos[1] + b * p1[1] + c * p2[1] + e * p3[1]))
                pos, i = p3, i + 6
        elif t == "Z":
            if cur:
                shapes.append(cur)
            cur, i = [], i + 1
        else:
            sys.exit(f"unexpected path token {t!r}")
    if cur:
        shapes.append(cur)
    color = tuple(int(fill[j:j + 2], 16) for j in (0, 2, 4))
    return vb, shapes, color


def draw_mark(img, box):
    """Draws the mark scaled to fit box=(x, y, w, h), keeping its aspect ratio, anchored top-left."""
    (vx, vy, vw, vh), shapes, color = mark_shapes()
    x, y, w, h = box
    scale = min(w / vw, h / vh)
    layer = Image.new("RGBA", (int(vw * scale * SS) + 2, int(vh * scale * SS) + 2), (0, 0, 0, 0))
    dr = ImageDraw.Draw(layer)
    for poly in shapes:
        dr.polygon([((px - vx) * scale * SS, (py - vy) * scale * SS) for px, py in poly], fill=color + (255,))
    layer = layer.resize((max(1, layer.width // SS), max(1, layer.height // SS)), Image.LANCZOS)
    img.alpha_composite(layer, (int(x), int(y)))


def font(weight, px):
    return ImageFont.truetype(os.path.join(FONTS, f"Archivo-{weight}.ttf"), max(1, round(px)))


def banner(w, h):
    # Laid out on a 328 x 628 design and scaled to each size.
    k = w / 328
    img = Image.new("RGBA", (w, h), GROUND + (255,))
    draw_mark(img, (48 * k, 64 * k, 112 * k, 120 * k))
    dr = ImageDraw.Draw(img)
    left = 48 * k
    title, tag1, tag2, label = font("Bold", 56 * k), font("Regular", 24 * k), font("Regular", 24 * k), font("Medium", 20 * k)
    bottom = h - 48 * k
    y_label = bottom - 20 * k * 1.2
    y_tag2 = y_label - 16 * k - 24 * k * 1.4
    y_tag1 = y_tag2 - 24 * k * 1.4
    y_title = y_tag1 - 16 * k - 56 * k * 1.1
    dr.text((left, y_title), "Aestra", font=title, fill=TEXT)
    dr.text((left, y_tag1), "Music, made on the", font=tag1, fill=TEXT_2)
    dr.text((left, y_tag2), "computer you have.", font=tag2, fill=TEXT_2)
    # Tracked uppercase label, as on the website: letter by letter with 0.08em extra spacing.
    x = left
    for ch in "BETA":
        dr.text((x, y_label), ch, font=label, fill=ACCENT_TEXT)
        x += dr.textlength(ch, font=label) + 0.08 * 20 * k
    return img.convert("RGB")


def corner(n):
    img = Image.new("RGBA", (n, n), GROUND + (255,))
    s = n * 0.58
    draw_mark(img, ((n - s * 0.932) / 2, (n - s) / 2, s * 0.932, s))
    return img.convert("RGB")


def main():
    for w, h in BANNERS:
        banner(w, h).save(os.path.join(HERE, f"banner-{w}x{h}.png"), optimize=True)
    for n in CORNERS:
        corner(n).save(os.path.join(HERE, f"corner-{n}.png"), optimize=True)
    print("wrote", len(BANNERS) + len(CORNERS), "pictures to", HERE)


if __name__ == "__main__":
    main()
