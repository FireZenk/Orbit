#!/usr/bin/env python3
"""Build a fake Memory Stick for testing Orbit in PPSSPP.

Creates invented "games" (no real titles or artwork) in every format Orbit
reads: homebrew / PSN / PS1 EBOOTs, plain ISO and CSO images.

usage: make_testdata.py <memstick_dir>
Needs: Pillow, the pspdev tools (mksfoex, pack-pbp) on PATH, macOS hdiutil.
"""
import math
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

from PIL import Image, ImageDraw, ImageFilter, ImageFont

MS = os.path.abspath(sys.argv[1])
FONT = "/System/Library/Fonts/Supplemental/Arial Bold.ttf"

GAMES = [
    # title, kind, palette (bg, accent), id
    ("Neon Drift", "iso", ((20, 10, 60), (255, 60, 200)), "ULES90001"),
    ("Skyward Isles", "cso", ((40, 120, 200), (255, 230, 140)), "ULUS90002"),
    ("Crimson Tactics", "iso", ((70, 10, 15), (255, 120, 60)), "ULES90003"),
    ("Deep Blue", "psn", ((5, 30, 70), (60, 220, 255)), "NPEZ90004"),
    ("Forest Tales", "iso", ((15, 60, 25), (190, 255, 120)), "ULES90005"),
    ("Iron Core", "cso", ((40, 40, 45), (255, 170, 40)), "ULUS90006"),
    ("Midnight City", "psn", ((15, 15, 40), (130, 110, 255)), "NPUZ90007"),
    ("Aurora Quest", "iso", ((10, 40, 50), (120, 255, 200)), "ULES90008"),
    ("Ember Saga", "ps1", ((60, 20, 5), (255, 150, 30)), "SLES90009"),
    ("Arctic Run", "ps1", ((180, 210, 240), (40, 90, 200)), "SCES90010"),
    ("Pixel Paint", "hb", ((240, 240, 250), (250, 80, 120)), ""),
    ("Zen Garden", "hb", ((30, 45, 30), (220, 200, 150)), ""),
    ("8bit Synth", "hb", ((25, 5, 40), (255, 240, 80)), ""),
    ("Solar Racer", "iso", ((90, 30, 0), (255, 210, 60)), "ULES90014"),
]


def font(size):
    try:
        return ImageFont.truetype(FONT, size)
    except OSError:
        return ImageFont.load_default()


def scene(w, h, bg, acc, seed):
    rnd = random.Random(seed)
    img = Image.new("RGB", (w, h), bg)
    glow = Image.new("RGB", (w, h), (0, 0, 0))
    d = ImageDraw.Draw(glow)
    for _ in range(5):
        r = rnd.uniform(0.15, 0.45) * w
        x, y = rnd.uniform(0, w), rnd.uniform(0, h)
        col = tuple(int(a * rnd.uniform(0.5, 1.0)) for a in acc)
        d.ellipse([x - r, y - r, x + r, y + r], fill=col)
    glow = glow.filter(ImageFilter.GaussianBlur(w * 0.08))
    img = Image.blend(img, glow, 0.7)
    d = ImageDraw.Draw(img)
    # simple "landscape" silhouette
    pts = [(0, h)]
    for i in range(0, 13):
        pts.append((i * w / 12, h * rnd.uniform(0.55, 0.8)))
    pts.append((w, h))
    d.polygon(pts, fill=tuple(int(c * 0.35) for c in bg))
    return img


def icon(title, bg, acc, seed, size=(144, 80)):
    w, h = size
    img = scene(w * 3, h * 3, bg, acc, seed)
    d = ImageDraw.Draw(img)
    f = font(int(h * 3 * (0.26 if w > h else 0.2)))
    lines = title.split(" ") if w <= h else [title]
    txt = "\n".join(lines)
    d.multiline_text((w * 1.5, h * 1.5), txt, font=f, fill=(255, 255, 255), anchor="mm", align="center",
                     stroke_width=4, stroke_fill=tuple(int(c * 0.3) for c in bg))
    return img.resize(size, Image.LANCZOS)


def write_sfo(path, title, category, disc_id):
    args = ["mksfoex", "-d", "MEMSIZE=1", "-s", f"CATEGORY={category}"]
    if disc_id:
        args += ["-s", f"DISC_ID={disc_id}"]
    subprocess.run(args + [title, path], check=True, stdout=subprocess.DEVNULL)


def make_pbp(dst_dir, title, category, disc_id, ico, pic):
    os.makedirs(dst_dir, exist_ok=True)
    with tempfile.TemporaryDirectory() as t:
        sfo = os.path.join(t, "PARAM.SFO")
        write_sfo(sfo, title, category, disc_id)
        ico_p, pic_p = os.path.join(t, "ICON0.PNG"), os.path.join(t, "PIC1.PNG")
        ico.save(ico_p)
        pic.save(pic_p)
        subprocess.run(["pack-pbp", os.path.join(dst_dir, "EBOOT.PBP"), sfo, ico_p, "NULL", "NULL", pic_p,
                        "NULL", "NULL", "NULL"], check=True, stdout=subprocess.DEVNULL)


def make_iso(dst, title, disc_id, ico, pic):
    with tempfile.TemporaryDirectory() as t:
        root = os.path.join(t, "root")
        pg = os.path.join(root, "PSP_GAME")
        os.makedirs(os.path.join(pg, "SYSDIR"))
        write_sfo(os.path.join(pg, "PARAM.SFO"), title, "UG", disc_id)
        ico.save(os.path.join(pg, "ICON0.PNG"))
        pic.save(os.path.join(pg, "PIC1.PNG"))
        open(os.path.join(pg, "SYSDIR", "EBOOT.BIN"), "wb").write(b"\0" * 2048)
        out = os.path.join(t, "img")
        subprocess.run(["hdiutil", "makehybrid", "-iso", "-default-volume-name", "UMD", "-o", out, root],
                       check=True, stdout=subprocess.DEVNULL)
        shutil.move(out + ".iso", dst)


def iso_to_cso(src, dst, block=2048):
    data = open(src, "rb").read()
    n = (len(data) + block - 1) // block
    index, chunks, pos = [], [], 24 + (n + 1) * 4
    for i in range(n):
        raw = data[i * block:(i + 1) * block].ljust(block, b"\0")
        c = zlib.compressobj(9, zlib.DEFLATED, -15)
        z = c.compress(raw) + c.flush()
        if len(z) >= block:
            index.append(pos | 0x80000000)
            z = raw
        else:
            index.append(pos)
        chunks.append(z)
        pos += len(z)
    index.append(pos)
    with open(dst, "wb") as f:
        f.write(b"CISO" + struct.pack("<IQIBB2x", 24, len(data), block, 1, 0))
        f.write(struct.pack(f"<{n + 1}I", *index))
        for z in chunks:
            f.write(z)


os.makedirs(os.path.join(MS, "ISO"), exist_ok=True)
os.makedirs(os.path.join(MS, "PSP", "GAME"), exist_ok=True)
for i, (title, kind, (bg, acc), disc) in enumerate(GAMES):
    seed = i * 7 + 3
    pic = scene(480, 272, bg, acc, seed)
    folder = title.upper().replace(" ", "")[:8]
    if kind == "ps1":
        make_pbp(os.path.join(MS, "PSP", "GAME", folder), title, "ME", disc, icon(title, bg, acc, seed, (80, 80)), pic)
    elif kind in ("hb", "psn"):
        make_pbp(os.path.join(MS, "PSP", "GAME", folder), title, "MG" if kind == "hb" else "EG", disc,
                 icon(title, bg, acc, seed), pic)
    else:
        iso = os.path.join(MS, "ISO", title.replace(" ", "_") + ".iso")
        make_iso(iso, title, disc, icon(title, bg, acc, seed), pic)
        if kind == "cso":
            iso_to_cso(iso, iso[:-4] + ".cso")
            os.remove(iso)
print("test memstick ready:", MS)
