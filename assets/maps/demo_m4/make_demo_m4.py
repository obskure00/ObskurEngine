#!/usr/bin/env python3
"""Builds the demo_m4 map (roadmap M4.7): a Tiled map painted with the devart terrain sheet.

The terrain tileset is an image collection whose tiles are rectangles of ../../devart/terrain.png,
so editing the devart art or the map in Tiled shows up in the running demo (hot reload, §13.3).
Writes demo_m4.tmj, terrain.tsj, heights.tsj and heights.png, props.tsj and props.png, and
fence.png. Run from the repository root after obskur_devart:

    python3 assets/maps/demo_m4/make_demo_m4.py

The files are meant to be edited in Tiled from here on; rerunning the script overwrites them.
"""
import json
from pathlib import Path

from PIL import Image

OUT = Path(__file__).resolve().parent
DEVART = OUT.parent.parent / "devart"
W, H = 20, 20


def prop(name, value, kind="string"):
    return {"name": name, "type": kind, "value": value}


def write_json(name, data):
    (OUT / name).write_text(json.dumps(data, indent=1) + "\n")


def diamond(color):
    img = Image.new("RGBA", (32, 16), (0, 0, 0, 0))
    for y in range(16):
        for x in range(32):
            dx, dy = x + 0.5 - 16.0, y + 0.5
            u, v = dy + dx / 2, dy - dx / 2
            if 0 <= u < 16 and 0 <= v < 16:
                img.putpixel((x, y), color)
    return img


def strip(tiles):
    out = Image.new("RGBA", (sum(t.width for t in tiles), max(t.height for t in tiles)))
    x = 0
    for t in tiles:
        out.paste(t, (x, 0))
        x += t.width
    return out


# The terrain sheet as an image collection of rectangles, with the engine's style properties.
sheet = json.loads((DEVART / "terrain.json").read_text())
size = Image.open(DEVART / "terrain.png").size
EDGES = ("left", "middle", "right", "single")


def style_of(name):
    for terrain, key in ((0, "grass"), (1, "dirt"), (2, "stone")):
        if name.startswith("top_" + key):
            return f"top:{terrain}"
    for face in ("south", "east"):
        for edge in EDGES:
            if name == f"cliff_{face}_{edge}":
                return f"{face}Cliff:{edge}"
    return {
        "ramp_n": "ramp:N", "ramp_w": "ramp:W", "stairs_n": "stairs:N",
        "ramp_side_south_e": "rampSouthSide:E", "ramp_side_south_w": "rampSouthSide:W",
        "ramp_side_east_n": "rampEastSide:N", "ramp_side_east_s": "rampEastSide:S",
    }.get(name)


terrain_tiles = []
for t in sheet["tiles"]:
    style = style_of(t["name"])
    if style is None:
        continue
    terrain_tiles.append({
        "id": len(terrain_tiles), "image": "../../devart/terrain.png",
        "imagewidth": size[0], "imageheight": size[1],
        "x": t["x"], "y": t["y"], "width": t["w"], "height": t["h"],
        "properties": [prop("name", t["name"]), prop("style", style)]})
write_json("terrain.tsj", {
    "type": "tileset", "version": "1.10", "tiledversion": "1.12.0", "name": "terrain",
    "tilewidth": 32, "tileheight": 32, "tilecount": len(terrain_tiles), "columns": 0,
    "margin": 0, "spacing": 0, "grid": {"orientation": "orthogonal", "width": 1, "height": 1},
    "tiles": terrain_tiles})

# Heights: level, terrain and shape per tile, and a hole; flat diamonds for the editor.
HEIGHTS = [
    ("grass", 0, 0, None), ("dirt", 0, 1, None), ("plateau", 1, 0, None),
    ("stone block", 2, 2, None), ("dirt ramp north", 0, 1, "rampN"), ("hole", None, None, None),
]
heights_img = strip([diamond((70 + 50 * (lv or 0), 70 + 50 * (lv or 0), 90, 255)
                             if lv is not None else (30, 30, 50, 255))
                     for _, lv, _, _ in HEIGHTS])
heights_img.save(OUT / "heights.png")
ht = []
for i, (name, level, terrain, shape) in enumerate(HEIGHTS):
    props = [prop("hole", True, "bool")] if level is None else [
        prop("level", level, "int"), prop("terrain", terrain, "int")]
    if shape:
        props.append(prop("shape", shape))
    ht.append({"id": i, "properties": [prop("name", name)] + props})
write_json("heights.tsj", {
    "type": "tileset", "version": "1.10", "tiledversion": "1.12.0", "name": "heights",
    "image": "heights.png", "imagewidth": heights_img.width, "imageheight": heights_img.height,
    "tilewidth": 32, "tileheight": 16, "tilecount": len(HEIGHTS), "columns": len(HEIGHTS),
    "margin": 0, "spacing": 0, "tiles": ht})

# Props: a two-frame torch with a collision box, offset to stand on the cell's centre.
POLE, FLAME, TIP = (92, 64, 44, 255), (226, 170, 70, 255), (214, 104, 52, 255)
frames = [Image.new("RGBA", (16, 16), (0, 0, 0, 0)) for _ in range(2)]
for f, img in enumerate(frames):
    for y in range(16):
        for x in range(16):
            if 7 <= x < 9 and y >= 6:
                img.putpixel((x, y), POLE)
            if 6 <= x < 10 and 2 <= y < 6 and not (f == 1 and y == 2):
                img.putpixel((x, y), FLAME if y > 3 else TIP)
props_img = strip(frames)
props_img.save(OUT / "props.png")
write_json("props.tsj", {
    "type": "tileset", "version": "1.10", "tiledversion": "1.12.0", "name": "props",
    "image": "props.png", "imagewidth": props_img.width, "imageheight": props_img.height,
    "tilewidth": 16, "tileheight": 16, "tilecount": 2, "columns": 2, "margin": 0, "spacing": 0,
    "tileoffset": {"x": 8, "y": -8},
    "tiles": [{"id": 0, "properties": [prop("zTop", 12, "int")],
               "animation": [{"tileid": 0, "duration": 250}, {"tileid": 1, "duration": 250}],
               "objectgroup": {"type": "objectgroup", "name": "", "objects": [
                   {"id": 1, "x": 6, "y": 12, "width": 4, "height": 4, "rotation": 0,
                    "visible": True, "name": "", "type": ""}]}}]})

# A fence section for a step of (8, −4) in the world: a post and two rails (Fence prefab).
POST, RAIL = (84, 60, 44, 255), (128, 96, 64, 255)
fence = Image.new("RGBA", (12, 18), (0, 0, 0, 0))
for y in range(2, 16):
    fence.putpixel((0, y), POST)
    fence.putpixel((1, y), POST)
for x in range(12):
    drop = (x + 3) // 6
    fence.putpixel((x, 5 + drop), RAIL)
    fence.putpixel((x, 10 + drop), RAIL)
fence.save(OUT / "fence.png")

# The map: grass with dirt paths, a plateau with a stone block and a ramp, a pond, torches,
# a fence and the hero.
heights = [[0] * W for _ in range(H)]
for y in range(H):
    for x in range(W):
        if y == 12 or x == 5:
            heights[y][x] = 1
        if 9 <= x <= 16 and 3 <= y <= 8:
            heights[y][x] = 2
        if 13 <= x <= 15 and 4 <= y <= 5:
            heights[y][x] = 3
        if 2 <= x <= 3 and 15 <= y <= 16:
            heights[y][x] = 5
heights[9][11] = heights[9][12] = 4  # the ramp onto the plateau, from the dirt path
for y in range(10, 12):
    heights[y][11] = heights[y][12] = 1
HG = 1
TG = HG + len(HEIGHTS)
PG = TG + len(terrain_tiles)
height_cells = [HG + heights[y][x] for y in range(H) for x in range(W)]
torches = [0] * (W * H)
for x, y in ((8, 11), (13, 11), (17, 2), (4, 13)):
    torches[y * W + x] = PG
objects = [
    {"id": 1, "name": "hero", "class": "Hero", "x": 104, "y": 200, "width": 0, "height": 0,
     "point": True, "rotation": 0, "visible": True},
]
fences = [
    {"id": 2, "name": "fence", "class": "Fence", "x": 0, "y": 0, "width": 0, "height": 0,
     "rotation": 0, "visible": True,
     "polyline": [{"x": 160, "y": 280}, {"x": 224, "y": 248}, {"x": 272, "y": 224}]},
]


def tile_layer(lid, name, cls, data, props=None):
    layer = {"id": lid, "name": name, "class": cls, "type": "tilelayer", "x": 0, "y": 0,
             "width": W, "height": H, "opacity": 1, "visible": True, "data": data}
    if props:
        layer["properties"] = props
    return layer


def object_layer(lid, name, cls, objs):
    return {"id": lid, "name": name, "class": cls, "type": "objectgroup", "x": 0, "y": 0,
            "opacity": 1, "visible": True, "draworder": "topdown", "objects": objs}


write_json("demo_m4.tmj", {
    "type": "map", "version": "1.10", "tiledversion": "1.12.0", "orientation": "isometric",
    "renderorder": "right-down", "infinite": False, "width": W, "height": H,
    "tilewidth": 32, "tileheight": 16, "nextlayerid": 5, "nextobjectid": 3,
    "properties": [prop("levelHeight", 16, "int")],
    "tilesets": [{"firstgid": HG, "source": "heights.tsj"},
                 {"firstgid": TG, "source": "terrain.tsj"},
                 {"firstgid": PG, "source": "props.tsj"}],
    "layers": [
        tile_layer(1, "Height", "Height", height_cells),
        tile_layer(2, "Torches", "Decor", torches, [prop("surface", "billboard")]),
        object_layer(3, "Entities", "Entities", objects),
        object_layer(4, "Fences", "Segment", fences),
    ]})
