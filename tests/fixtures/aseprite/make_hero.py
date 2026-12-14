#!/usr/bin/env python3
"""Builds the hero fixture exports (roadmap M4.2) from the devart character.

The files are what `obskur_cook aseprite` writes for hero.aseprite: a horizontal-strip sheet
hero.png, its @normal and @depth layers as sheets of the same layout, and the JSON in Aseprite's
json-array layout with tags, layers and slices. Run from the repository root:

    python3 tests/fixtures/aseprite/make_hero.py
"""
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
OUT = Path(__file__).resolve().parent
FW, FH = 16, 24

char = Image.open(ROOT / "assets/devart/character.png").convert("RGBA")
# devart rows: 0 down (south), 1 left (west), 2 right (east), 3 up (north); 4 walk frames each.
def devart(row, col):
    return char.crop((col * FW, row * FH, col * FW + FW, row * FH + FH))

frames = []  # (image, duration ms)
for row in (0, 2, 3):  # walk_s, walk_e, walk_n; walk_w comes from the mirror rule
    for col in range(4):
        frames.append((devart(row, col), 120))
for col, ms in ((0, 200), (2, 200), (0, 260)):  # idle: pingpong over 3 frames
    img = devart(0, col)
    if col == 0 and ms == 260:  # the middle idle frame breathes: one pixel lower head row
        img = img.transform(img.size, Image.AFFINE, (1, 0, 0, 0, 1, -1))
    frames.append((img, ms))
for i, ms in enumerate((80, 80, 160)):  # attack_e, once: a blade grows to the right
    img = devart(2, 0).copy()
    for x in range(10, 10 + 2 * (i + 1)):
        if x < FW:
            img.putpixel((x, 12), (214, 214, 200, 255))
    frames.append((img, ms))

n = len(frames)
sheet = Image.new("RGBA", (FW * n, FH), (0, 0, 0, 0))
normal = Image.new("RGBA", (FW * n, FH), (0, 0, 0, 0))
depth = Image.new("RGBA", (FW * n, FH), (0, 0, 0, 0))
for i, (img, _) in enumerate(frames):
    sheet.paste(img, (i * FW, 0))
    for y in range(FH):
        for x in range(FW):
            if img.getpixel((x, y))[3] < 128:
                continue
            # A rounded body: normals lean out to the sides; the chest bulges 2 px toward the
            # camera in the depth layer.
            normal.putpixel((i * FW + x, y), (128 + (x - 8) * 12, 128 - (y - 12) * 4, 230, 255))
            if 5 <= x <= 10 and 8 <= y <= 16:
                depth.putpixel((i * FW + x, y), (130, 0, 0, 255))

sheet.save(OUT / "hero.png")
normal.save(OUT / "hero@normal.png")
depth.save(OUT / "hero@depth.png")

tags = [
    ("walk_s", 0, 3, "forward", None, "1:footstep 3:footstep"),
    ("walk_e", 4, 7, "forward", None, "1:footstep 3:footstep"),
    ("walk_n", 8, 11, "forward", None, "1:footstep 3:footstep"),
    ("idle", 12, 14, "pingpong", None, None),
    ("attack_e", 15, 17, "forward", "1", "1:hitbox:on 2:hitbox:off"),
]
layers = ["body", "@normal", "@depth"]

out = ['{ "frames": [']
items = []
for i, (_, ms) in enumerate(frames):
    items.append(
        "   {\n"
        f'    "filename": "hero {i}.aseprite",\n'
        f'    "frame": {{ "x": {i * FW}, "y": 0, "w": {FW}, "h": {FH} }},\n'
        '    "rotated": false,\n'
        '    "trimmed": false,\n'
        f'    "spriteSourceSize": {{ "x": 0, "y": 0, "w": {FW}, "h": {FH} }},\n'
        f'    "sourceSize": {{ "w": {FW}, "h": {FH} }},\n'
        f'    "duration": {ms}\n'
        "   }"
    )
out.append(",\n".join(items))
out.append(" ],")
out.append(' "meta": {')
out.append('  "app": "https://www.aseprite.org/",')
out.append('  "version": "1.3.10-x64",')
out.append('  "image": "hero.png",')
out.append('  "format": "RGBA8888",')
out.append(f'  "size": {{ "w": {FW * n}, "h": {FH} }},')
out.append('  "scale": "1",')
out.append('  "frameTags": [')
tag_lines = []
for name, a, b, d, rep, data in tags:
    line = f'   {{ "name": "{name}", "from": {a}, "to": {b}, "direction": "{d}"'
    if rep:
        line += f', "repeat": "{rep}"'
    line += ', "color": "#000000ff"'
    if data:
        line += f', "data": "{data}"'
    tag_lines.append(line + " }")
out.append(",\n".join(tag_lines))
out.append("  ],")
out.append('  "layers": [')
out.append(",\n".join(f'   {{ "name": "{l}", "opacity": 255, "blendMode": "normal" }}' for l in layers))
out.append("  ],")
out.append('  "slices": [')
slices = [
    '   { "name": "pivot", "color": "#0000ffff", "keys": [{ "frame": 0, "bounds": {"x": 7, "y": 22, "w": 2, "h": 2 }, "pivot": {"x": 1, "y": 1 } }] }',
    '   { "name": "hit:body", "color": "#ff0000ff", "keys": [{ "frame": 0, "bounds": {"x": 4, "y": 6, "w": 8, "h": 17 } }, { "frame": 15, "bounds": {"x": 4, "y": 6, "w": 10, "h": 17 } }] }',
    '   { "name": "attach:hand", "color": "#00ff00ff", "data": "weapon", "keys": [{ "frame": 15, "bounds": {"x": 10, "y": 11, "w": 3, "h": 3 }, "pivot": {"x": 0, "y": 1 } }] }',
]
out.append(",\n".join(slices))
out.append("  ]")
out.append(" }")
out.append("}")
(OUT / "hero.json").write_text("\n".join(out) + "\n")
print(f"wrote {n} frames")


# --- hero.aseprite: the source the exports come from ---------------------------------------------
# Written from the Aseprite file format specification (docs/ase-file-specs.md in the Aseprite
# repository): RGBA, one cel per layer and frame (zlib-compressed), tags with their user data
# (frame events) and slices with pivots and user data. `obskur_cook aseprite` exports it again.
import struct
import zlib


def word(v):
    return struct.pack("<H", v)


def short(v):
    return struct.pack("<h", v)


def dword(v):
    return struct.pack("<I", v)


def long_(v):
    return struct.pack("<i", v)


def string(s):
    b = s.encode("utf-8")
    return word(len(b)) + b


def chunk(kind, data):
    return dword(len(data) + 6) + word(kind) + data


def user_data(text):
    return chunk(0x2020, dword(1) + string(text))


LOOP = {"forward": 0, "reverse": 1, "pingpong": 2, "pingpong_reverse": 3}
layer_images = [sheet, normal, depth]

file_frames = []
for i, (_, ms) in enumerate(frames):
    chunks = []
    if i == 0:
        for name in layers:
            chunks.append(chunk(0x2004, word(3) + word(0) + word(0) + word(0) + word(0) + word(0) +
                                bytes([255, 0, 0, 0]) + string(name)))
        tag_data = b""
        for name, a, b, d, rep, data in tags:
            tag_data += (word(a) + word(b) + bytes([LOOP[d]]) + word(int(rep or 0)) + bytes(6) +
                         bytes([0, 0, 0]) + bytes(1) + string(name))
        chunks.append(chunk(0x2018, word(len(tags)) + bytes(8) + tag_data))
        for name, a, b, d, rep, data in tags:
            chunks.append(user_data(data or "") if data else chunk(0x2020, dword(0)))
        slice_specs = [
            ("pivot", "", [(0, 7, 22, 2, 2, (1, 1))]),
            ("hit:body", "", [(0, 4, 6, 8, 17, None), (15, 4, 6, 10, 17, None)]),
            ("attach:hand", "weapon", [(15, 10, 11, 3, 3, (0, 1))]),
        ]
        for name, data, keys in slice_specs:
            has_pivot = any(k[5] for k in keys)
            body = dword(len(keys)) + dword(2 if has_pivot else 0) + dword(0) + string(name)
            for f, x, y, w, h, pivot in keys:
                body += dword(f) + long_(x) + long_(y) + dword(w) + dword(h)
                if has_pivot:
                    px, py = pivot or (0, 0)
                    body += long_(px) + long_(py)
            chunks.append(chunk(0x2022, body))
            if data:
                chunks.append(user_data(data))
    for layer, img in enumerate(layer_images):
        cel = img.crop((i * FW, 0, i * FW + FW, FH))
        if cel.getbbox() is None:
            continue  # an empty cel is not stored
        pixels = zlib.compress(cel.tobytes(), 9)
        chunks.append(chunk(0x2005, word(layer) + short(0) + short(0) + bytes([255]) + word(2) +
                            short(0) + bytes(5) + word(FW) + word(FH) + pixels))
    body = b"".join(chunks)
    header = dword(16 + len(body)) + word(0xF1FA) + word(min(len(chunks), 0xFFFF)) + word(ms) + \
        bytes(2) + dword(len(chunks))
    file_frames.append(header + body)

frames_bytes = b"".join(file_frames)
header = (word(0xA5E0) + word(n) + word(FW) + word(FH) + word(32) + dword(1) + word(100) +
          dword(0) + dword(0) + bytes([0, 0, 0, 0]) + word(0) + bytes([1, 1]) + short(0) +
          short(0) + word(16) + word(16) + bytes(84))
data = dword(4 + len(header) + len(frames_bytes)) + header + frames_bytes
(OUT / "hero.aseprite").write_bytes(data)
print(f"wrote hero.aseprite ({len(data)} bytes)")
