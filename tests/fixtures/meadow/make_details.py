"""Rebuild the painted M20.2 example from meadow.tmj. Replaces details.tmj."""

import json
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).parent


def write(name, obj):
    (ROOT / name).write_text(
        json.dumps(obj, separators=(",", ":")) + "\n", encoding="utf-8"
    )


def prop(name, kind, value):
    return dict(name=name, type=kind, value=value)


def sheet(name, image, width, props):
    image.save(ROOT / f"{name}.png")
    write(
        f"{name}.tsj",
        dict(
            type="tileset",
            version="1.10",
            name=name,
            image=f"{name}.png",
            imagewidth=image.width,
            imageheight=image.height,
            tilewidth=width,
            tileheight=image.height,
            tilecount=len(props),
            columns=len(props),
            margin=0,
            spacing=0,
            tiles=[dict(id=i, properties=p) for i, p in enumerate(props)],
        ),
    )


plants = Image.new("RGBA", (24, 10))
pen = ImageDraw.Draw(plants)
for x in (4, 12, 20):
    pen.line([(x - 3, 6), (x, 9), (x + 2, 5)], "#345535", 2)
    pen.line([(x, 8), (x - 1, 3)], "#c3be69")
    pen.point((x + 2, 5), "#dcdd83")
    if x > 4:
        pen.rectangle((x - 2, 1, x, 3), "#fff1bd" if x == 12 else "#bd81e0")
        pen.point((x - 1, 2), "#eaa332")
sheet("flowers", plants, 8, [[prop("weight", "int", 5)], [], []])

details = Image.new("RGBA", (96, 16))
pen = ImageDraw.Draw(details)
for x in (16, 48):
    pen.polygon(
        [(x, 0), (x + 15, 8), (x, 15), (x - 15, 8)], "#387349" if x == 16 else "#93b659"
    )
for x, y in [(69, 7), (77, 4), (86, 10), (80, 12), (82, 7)]:
    pen.line([(x - 1, y + 1), (x + 2, y + 1)], "#4c542e")
    pen.line([(x, y), (x + 2, y)], "#f2ae4e")
sheet(
    "details",
    details,
    32,
    [[prop("density", "float", 1.0)], [prop("density", "float", 0.25)], []],
)

m = json.loads((ROOT / "meadow.tmj").read_text())
m["tilesets"].append(dict(firstgid=201, source="details.tsj"))
w = m["width"]
cover = [0] * w**2
exclude = cover.copy()
decal = cover.copy()
for i, tile in enumerate(m["layers"][0]["data"]):
    y, x = divmod(i, w)
    if 20 <= x <= 43 and 20 <= y <= 43:
        cover[i] = 202 if x < 26 else 201
        if tile != 1 or (y == 32 and x == 33):
            exclude[i] = 201
for x, y in ((33, 34), (31, 32), (34, 37)):
    decal[y * w + x] = 203


def layer(kind, data, props, name=None):
    m["layers"].append(
        dict(
            m["layers"][0],
            id=m["nextlayerid"],
            name=name or kind,
            data=data,
            properties=props,
            **{"class": kind},
        )
    )
    m["nextlayerid"] += 1


layer(
    "GroundCover",
    cover,
    [
        prop("biomeBrush", "string", "Wildflowers"),
        prop("set", "file", "flowers.tsj"),
        prop("density", "float", 3),
        prop("clusterSize", "int", 4),
    ],
    "Wildflowers",
)
layer("DetailExclude", exclude, [])
layer(
    "Decor",
    decal,
    [
        prop("detailDecal", "bool", True),
        prop("surface", "string", "flat"),
        prop("zOffset", "float", 1),
    ],
)
write("details.tmj", m)
