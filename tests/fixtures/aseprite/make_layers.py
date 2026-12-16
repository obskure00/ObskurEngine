#!/usr/bin/env python3
"""Builds equipment layer sheets for the hero fixture (roadmap M12.5).

A layer sheet has the hero sheet's layout (same frames, tags and pivot), so the hero's Animator
drives it: hero_armour.png covers the torso in steel (three key colours a palette swap can
recolour), hero_sword.png puts a sword in the hand of each frame. Each gets the hero's @depth and
@normal so it sits at the body's depth. Run from the repository root after make_hero.py:

    python3 tests/fixtures/aseprite/make_layers.py
"""
import json
import shutil
from pathlib import Path

from PIL import Image

OUT = Path(__file__).resolve().parent
FW, FH = 16, 24
STEEL = [(96, 104, 124, 255), (150, 160, 180, 255), (212, 218, 230, 255)]  # dark, mid, light
BLADE, EDGE = (200, 205, 215, 255), (244, 244, 248, 255)
GRIP, GUARD = (110, 78, 40, 255), (204, 170, 60, 255)

hero = Image.open(OUT / "hero.png").convert("RGBA")
n = hero.width // FW
meta = json.loads((OUT / "hero.json").read_text())

armour = Image.new("RGBA", hero.size, (0, 0, 0, 0))
for f in range(n):
    for y in range(10, 18):
        for x in range(FW):
            r, g, b, a = hero.getpixel((f * FW + x, y))
            if a == 0:
                continue
            lum = (r + g + b) // 3
            if lum < 45:  # the outline stays the body's
                continue
            armour.putpixel((f * FW + x, y), STEEL[0] if lum < 80 else STEEL[1] if lum < 130 else STEEL[2])

sword = Image.new("RGBA", hero.size, (0, 0, 0, 0))
def put(f, x, y, c):
    if 0 <= x < FW and 0 <= y < FH:
        sword.putpixel((f * FW + x, y), c)

for f in range(n):
    if f < 4 or 12 <= f < 15:  # south and idle: upright in the right hand (image right)
        for y in range(7, 15):
            put(f, 13, y, EDGE if y == 7 else BLADE)
        for x in (12, 13, 14):
            put(f, x, 15, GUARD)
        put(f, 13, 16, GRIP)
    elif f < 8:  # east: held forward
        for x in range(9, 15):
            put(f, x, 15, EDGE if x == 14 else BLADE)
        for y in (14, 15, 16):
            put(f, 8, y, GUARD)
        put(f, 7, 15, GRIP)
    elif f < 12:  # north: upright on the image's left
        for y in range(7, 15):
            put(f, 2, y, EDGE if y == 7 else BLADE)
        for x in (1, 2, 3):
            put(f, x, 15, GUARD)
        put(f, 2, 16, GRIP)
    else:  # attack_e: a thrust along row 12
        reach = 3 + 2 * (f - 15)
        for x in range(10, min(FW, 10 + reach + 2)):
            put(f, x, 12, EDGE if x == min(FW, 10 + reach + 2) - 1 else BLADE)
        for y in (11, 12, 13):
            put(f, 9, y, GUARD)

for name, image in (("hero_armour", armour), ("hero_sword", sword)):
    image.save(OUT / f"{name}.png")
    for suffix in ("@depth", "@normal"):
        shutil.copyfile(OUT / f"hero{suffix}.png", OUT / f"{name}{suffix}.png")
    m = json.loads(json.dumps(meta))
    m["meta"]["image"] = f"{name}.png"
    (OUT / f"{name}.json").write_text(json.dumps(m, indent=1) + "\n")
