"""Original M20 terrain palette. Run explicitly to replace the example map and tiles."""

import json
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).parent
COLORS = [(93, 124, 66), (180, 140, 96), (119, 114, 122), (65, 94, 64)]
sheet = Image.new("RGBA", (32 * 16, 16 * 10))
tiles = []


def tile(base, target, style, edges=0, corners=0, weight=1, marker=False):
    index = len(tiles)
    props = [dict(name="style", type="string", value=style)] if style else []
    if marker:
        props.append(dict(name="terrain", type="int", value=base))
    if weight != 1:
        props.append(dict(name="topWeight", type="int", value=weight))
    tiles.append(dict(id=index, properties=props))
    for x in range(32):
        for y in range(16):
            u = y + 0.5 + (x - 15.5) / 2
            v = y + 0.5 - (x - 15.5) / 2
            if not (0 <= u < 16 and 0 <= v < 16):
                continue
            d = (v, 16 - u, 16 - v, u)
            noise = (x * 7 + y * 13 + x * y * 3 + index * 19) % 17
            border = any(
                (edges & (1 << i) and d[i] < 2 + noise / 6)
                or (corners & (1 << i) and d[i] + d[(i + 1) % 4] < 4 + noise / 8)
                for i in range(4)
            )
            terrain = target if border else base
            shade = noise - 8
            if terrain == 2 and (
                int(v) % 8 == 0 or (int(u) + int(v // 8) * 6) % 16 == 0
            ):
                shade -= 31
            if terrain in (0, 3) and noise == 1:
                shade += 35
            if marker and not border and abs(x - 16) + 2 * abs(y - 8) < 6 and base == 2:
                shade += 65
            sheet.putpixel(
                (index % 16 * 32 + x, index // 16 * 16 + y),
                tuple(channel + shade for channel in COLORS[terrain]) + (255,),
            )


for terrain in range(4):
    tile(
        terrain,
        terrain,
        "" if terrain == 2 else f"top:{terrain}",
        weight=3,
        marker=True,
    )
tile(0, 0, "top:0")
tile(2, 2, "top:2")  # The engraved stone is reserved for hand placement.
for source, dest in [(0, 1), (1, 2), (2, 3)]:
    for edge in range(16):
        for corner in range(16):
            if not (edge or corner) or corner & (edge | edge >> 1 | edge << 3):
                continue
            tile(source, dest, f"blend:{source}/{dest}/{edge}/{corner}", edge, corner)

sheet.save(ROOT / "meadow.png")


def write(name, obj):
    (ROOT / name).write_text(
        json.dumps(obj, separators=(",", ":")) + "\n", encoding="utf-8"
    )


write(
    "meadow.tsj",
    dict(
        type="tileset",
        version="1.10",
        name="meadow",
        image="meadow.png",
        imagewidth=sheet.width,
        imageheight=sheet.height,
        tilewidth=32,
        tileheight=16,
        tilecount=len(tiles),
        columns=16,
        margin=0,
        spacing=0,
        tiles=tiles,
    ),
)

width = 48
height = [1] * width**2
ground = [0] * width**2
for row in range(width):
    for col in range(width):
        i = row * width + col
        if abs(col - (29 if row >= 31 else 30)) <= 1:
            height[i] = 2
        if 25 <= row <= 30 and 28 <= col <= 36:
            height[i] = 4 if (col, row) in [(33, 29), (34, 29), (33, 28)] else 3
ground[32 * width + 33] = 3
layers = []
for name, data in [("Height", height), ("Ground", ground)]:
    layers.append(
        dict(
            id=len(layers) + 1,
            name=name,
            type="tilelayer",
            x=0,
            y=0,
            width=width,
            height=width,
            visible=True,
            opacity=1,
            data=data,
            **{"class": name},
        )
    )
write(
    "meadow.tmj",
    dict(
        type="map",
        version="1.10",
        orientation="isometric",
        renderorder="right-down",
        infinite=False,
        width=width,
        height=width,
        tilewidth=32,
        tileheight=16,
        nextlayerid=3,
        nextobjectid=1,
        tilesets=[dict(firstgid=1, source="meadow.tsj")],
        layers=layers,
    ),
)
