#!/usr/bin/env python3
"""Generate Orbit's own XMB icon (ICON0.PNG 144x80) and background (PIC1.PNG 480x272)."""
import math
import os
import sys

from PIL import Image, ImageDraw, ImageFilter

OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "assets")
os.makedirs(OUT, exist_ok=True)


def backdrop(w, h, scale):
    img = Image.new("RGB", (w, h), (10, 10, 22))
    glow = Image.new("RGB", (w, h), (0, 0, 0))
    d = ImageDraw.Draw(glow)
    blobs = [(0.25, 0.35, 0.55, (70, 80, 255)), (0.78, 0.7, 0.5, (210, 60, 200)), (0.6, 0.15, 0.35, (40, 190, 255))]
    for bx, by, br, col in blobs:
        r = br * w
        d.ellipse([bx * w - r, by * h - r, bx * w + r, by * h + r], fill=col)
    glow = glow.filter(ImageFilter.GaussianBlur(w * 0.16))
    img = Image.blend(img, glow, 0.85)
    return img


def orbit_mark(img, cx, cy, r, width):
    d = ImageDraw.Draw(img, "RGBA")
    # tilted orbit ring
    ring = Image.new("RGBA", img.size, (0, 0, 0, 0))
    rd = ImageDraw.Draw(ring)
    rd.ellipse([cx - r * 1.6, cy - r * 0.55, cx + r * 1.6, cy + r * 0.55], outline=(255, 255, 255, 200), width=width)
    ring = ring.rotate(-14, center=(cx, cy), resample=Image.BICUBIC)
    img.alpha_composite(ring) if img.mode == "RGBA" else img.paste(ring, (0, 0), ring)
    # planet
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=(245, 245, 255, 255))
    # moon on the ring
    a = math.radians(-30)
    mx, my = cx + math.cos(a) * r * 1.55, cy + math.sin(a) * r * 0.5 - r * 0.25
    mr = r * 0.22
    d.ellipse([mx - mr, my - mr, mx + mr, my + mr], fill=(140, 200, 255, 255))


# ICON0 144x80, drawn at 4x and downsampled for clean edges
S = 4
icon = backdrop(144 * S, 80 * S, S).convert("RGBA")
orbit_mark(icon, 40 * S, 40 * S, 15 * S, 3 * S)
d = ImageDraw.Draw(icon)
try:
    from PIL import ImageFont
    font = ImageFont.truetype("/System/Library/Fonts/Supplemental/Arial Rounded Bold.ttf", 30 * S)
except Exception:
    font = None
d.text((70 * S, 40 * S), "Orbit", fill=(255, 255, 255, 255), font=font, anchor="lm")
icon = icon.resize((144, 80), Image.LANCZOS)
icon.save(os.path.join(OUT, "ICON0.PNG"))

pic = backdrop(480, 272, 1)
pic = pic.filter(ImageFilter.GaussianBlur(2))
pic.save(os.path.join(OUT, "PIC1.PNG"))
print("assets written to", os.path.abspath(OUT))
