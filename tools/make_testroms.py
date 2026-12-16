"""Fake ROMs for every console (invented titles) (invented titles) + box art / snaps for testing Orbit.

usage: make_testroms.py <memstick_dir>   (run after make_testdata.py)
"""
import os, sys
from PIL import Image, ImageDraw, ImageFont
MS = sys.argv[1]
FONT = "/System/Library/Fonts/Supplemental/Arial Bold.ttf"

def gba(code, title):
    b = bytearray(0x8000)
    b[0xA0:0xAC] = title.upper().encode()[:12].ljust(12, b"\0")
    b[0xAC:0xB0] = code.encode()
    b[0xB2] = 0x96
    return bytes(b)

def gb(title, cgb):
    b = bytearray(0x8000)
    b[0x134:0x143] = title.upper().encode()[:15].ljust(15, b"\0")
    b[0x143] = cgb
    return bytes(b)

def art(path, size, bg, fg, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    im = Image.new("RGB", size, bg)
    d = ImageDraw.Draw(im)
    f = ImageFont.truetype(FONT, size[1] // 8)
    d.rectangle([size[0]*0.08, size[1]*0.08, size[0]*0.92, size[1]*0.92], outline=fg, width=max(2, size[0]//60))
    d.text((size[0]*0.14, size[1]*0.4), text, fill=fg, font=f)
    im.save(path)

roms = [
    ("GBA", "Lumen Knights (Europe).gba", gba("BLKP", "LUMEN"), ((30, 20, 80), (255, 200, 90)), True, True),
    ("GBA", "Coral Reef Racer (USA).gba", gba("BCRE", "CORAL"), ((10, 80, 120), (120, 255, 220)), True, False),
    ("GBA", "Tiny Tactics (Spain).gba", gba("BTTS", "TINY"), None, False, False),
    ("GB", "Moss Hollow (Europe) [!].gb", gb("MOSS", 0x00), ((40, 70, 20), (200, 240, 120)), True, True),
    ("GB", "0042 - Pocket Comet (World).gbc", gb("COMET", 0xC0), None, False, False),
    ("GB/Eris Games", "Starlit Garden.gb", gb("STARLIT", 0x80), None, False, False),
]
for folder, name, data, pal, box, snap in roms:
    d = os.path.join(MS, "ROMS", folder)
    os.makedirs(d, exist_ok=True)
    open(os.path.join(d, name), "wb").write(data)
    base = os.path.splitext(name)[0]
    if box:
        art(os.path.join(d, "boxart", base + ".png"), (900, 860), pal[0], pal[1], base.split(" (")[0])
    if snap:
        art(os.path.join(d, "snap", base + ".png"), (240, 160) if name.endswith("gba") else (160, 144), pal[1], pal[0], "snap")
# Other consoles: content does not matter, the folder or extension decides.
blank = bytes(0x4000)
others = [
    ("NES", "Pixel Plumber Quest (USA).nes"), ("NES/Homebrew", "Lantern Cave.nes"),
    ("SNES", "Sky Courier (Europe).sfc"), ("Mega Drive", "Turbo Hedge Run (Europe).bin"),
    ("Mega Drive", "Neon Brawler (USA).md"), ("Master System", "Castle of Echoes (Europe).sms"),
    ("Game Gear", "Pocket Rally (Japan).gg"), ("PCE", "Star Lancer (Japan).pce"),
    ("NGPC", "Card Duel Pocket (World).ngc"), ("WonderSwan", "Swan Puzzle (Japan).ws"),
    ("Lynx", "Desert Strike Kid (USA).lnx"), ("MSX", "Ninja Lab.rom"), ("ZX Spectrum", "Manic Mole.tzx"),
    ("Arcade", "dkong3.zip"), ("PICO8", "celeste-ish.p8.png"), ("", "Loose Cart (Europe).sms"),
]
for folder, name in others:
    d = os.path.join(MS, "ROMS", folder)
    os.makedirs(d, exist_ok=True)
    open(os.path.join(d, name), "wb").write(blank)
# A file the scanner must ignore: .bin outside a console folder.
open(os.path.join(MS, "ROMS", "stray.bin"), "wb").write(blank)
print("roms ready")
