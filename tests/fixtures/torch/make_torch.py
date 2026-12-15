#!/usr/bin/env python3
"""Builds the torch fixture (roadmap M5.7): an animated torch whose `light:flame` slice moves with
its flame, in the layout `obskur_cook aseprite` writes (a horizontal-strip sheet torch.png, its
@emissive layer as a sheet of the same layout, and Aseprite's json-array JSON). Run from the
repository root:

    python3 tests/fixtures/torch/make_torch.py
"""
from pathlib import Path

from PIL import Image

OUT = Path(__file__).resolve().parent
FW, FH = 12, 24
POLE = (92, 64, 44, 255)
BAND = (60, 52, 48, 255)
FLAME = [(255, 214, 120, 255), (255, 150, 60, 255), (220, 80, 30, 255)]
# The flame leans left and right across the four frames: its tip's x in each.
TIPS = [3, 5, 8, 6]

frames, glows = [], []
for tip in TIPS:
    img = Image.new("RGBA", (FW, FH), (0, 0, 0, 0))
    glow = Image.new("RGBA", (FW, FH), (0, 0, 0, 0))
    for y in range(9, FH):
        for x in (5, 6):
            img.putpixel((x, y), BAND if y in (9, 10) else POLE)
    # The flame: rows 1 to 8, from the tip at the top down to the cup over x 4..7.
    for y in range(1, 9):
        t = (y - 1) / 7.0  # 0 at the tip, 1 at the cup
        cx = tip + (5.5 - tip) * t
        half = 0.5 + 1.6 * t
        for x in range(FW):
            if abs(x + 0.5 - (cx + 0.5)) <= half:
                core = abs(x + 0.5 - (cx + 0.5)) <= half * 0.45 and y > 3
                c = FLAME[0] if core else (FLAME[1] if y > 2 else FLAME[2])
                img.putpixel((x, y), c)
                glow.putpixel((x, y), c[:3] + (255,))
    frames.append(img)
    glows.append(glow)

n = len(frames)
sheet = Image.new("RGBA", (FW * n, FH), (0, 0, 0, 0))
emissive = Image.new("RGBA", (FW * n, FH), (0, 0, 0, 0))
for i in range(n):
    sheet.paste(frames[i], (i * FW, 0))
    emissive.paste(glows[i], (i * FW, 0))
sheet.save(OUT / "torch.png")
emissive.save(OUT / "torch@emissive.png")

out = ["{", '"frames": [']
for i in range(n):
    comma = "," if i + 1 < n else ""
    out.append(
        f'  {{ "filename": "torch {i}.aseprite", "frame": {{ "x": {i * FW}, "y": 0, "w": {FW}, '
        f'"h": {FH} }}, "rotated": false, "trimmed": false, "spriteSourceSize": {{ "x": 0, '
        f'"y": 0, "w": {FW}, "h": {FH} }}, "sourceSize": {{ "w": {FW}, "h": {FH} }}, '
        f'"duration": 150 }}{comma}'
    )
out.append("],")
keys = ", ".join(
    f'{{ "frame": {i}, "bounds": {{ "x": {tip}, "y": 2, "w": 1, "h": 1 }}, '
    f'"pivot": {{ "x": 0, "y": 0 }} }}'
    for i, tip in enumerate(TIPS)
)
out.append('"meta": {')
out.append('  "app": "https://www.aseprite.org/",')
out.append('  "image": "torch.png",')
out.append('  "format": "RGBA8888",')
out.append(f'  "size": {{ "w": {FW * n}, "h": {FH} }},')
out.append('  "scale": "1",')
out.append(
    '  "frameTags": [ { "name": "burn", "from": 0, "to": 3, "direction": "forward", '
    '"color": "#000000ff" } ],'
)
out.append(
    '  "layers": [ { "name": "torch", "opacity": 255, "blendMode": "normal" }, '
    '{ "name": "@emissive", "opacity": 255, "blendMode": "normal" } ],'
)
out.append(
    '  "slices": [ { "name": "pivot", "color": "#0000ffff", "keys": [ { "frame": 0, '
    '"bounds": { "x": 5, "y": 22, "w": 2, "h": 2 }, "pivot": { "x": 1, "y": 1 } } ] }, '
    '{ "name": "light:flame", "color": "#ffa000ff", '
    '"data": "color=#ffa040 radius=44 intensity=2.5", "keys": [ ' + keys + " ] } ]"
)
out.append("}")
out.append("}")
(OUT / "torch.json").write_text("\n".join(out) + "\n")
print("wrote torch.png, torch@emissive.png and torch.json")
