#!/usr/bin/env python3
"""Builds the Tiled fixtures (roadmap M4.4): tileset images, tilesets and two maps.

two_level.tmj is the two-level map of tests/render/terrain_test.cpp painted in Tiled form: its
tiles are the same pixels as the test's code-built tiles (the render test checks this), so the
loaded map must match the `terrain_two_level` golden. features.tmj exercises the other layer
classes: Ground, Decor (an animated billboard with per-tile collision), CliffFace, Collision and
Entities. Run from the repository root:

    python3 tests/fixtures/tiled/make_tiled.py
"""
import json
from pathlib import Path

from PIL import Image

OUT = Path(__file__).resolve().parent


def clamp(v):
    return max(0, min(255, v))


def shaded(c, shade):
    return (clamp(c[0] + shade), clamp(c[1] + shade), clamp(c[2] + shade), c[3])


def pattern(x, y, seed):
    if (x * 3 + y * 5 + seed * 7) % 11 == 0:
        return 30
    return (((x + y) // 4 + seed) % 2) * -12


def make_top(base, seed):
    img = Image.new("RGBA", (32, 16), (0, 0, 0, 0))
    for y in range(16):
        for x in range(32):
            dx, dy = x + 0.5 - 16.0, y + 0.5
            u, v = dy + dx / 2, dy - dx / 2
            if u < 0 or u >= 16 or v < 0 or v >= 16:
                continue
            img.putpixel((x, y), shaded(base, pattern(x, y, seed)))
    return img


def make_cliff(base, seed, mark, east):
    img = Image.new("RGBA", (16, 24), (0, 0, 0, 0))
    for y in range(24):
        for x in range(16):
            along = 16.0 - (x + 0.5) if east else x + 0.5
            dz = y + 0.5 - along / 2
            if dz < 0 or dz >= 16:
                continue
            shade = pattern(x, y, seed)
            if ((mark & 1) and x < 2) or ((mark & 2) and x > 13):
                shade = -60
            img.putpixel((x, y), shaded(base, shade - 20 if east else shade))
    return img


def strip(tiles):
    w = sum(t.width for t in tiles)
    out = Image.new("RGBA", (w, max(t.height for t in tiles)), (0, 0, 0, 0))
    x = 0
    for t in tiles:
        out.paste(t, (x, 0))
        x += t.width
    return out


def prop(name, value, kind="string", ptype=None):
    p = {"name": name, "type": kind, "value": value}
    if ptype:
        p["propertytype"] = ptype
    return p


def tileset(name, image, img, tw, th, count, tiles, offset=None):
    ts = {
        "type": "tileset", "version": "1.10", "tiledversion": "1.12.0", "name": name,
        "image": image, "imagewidth": img.width, "imageheight": img.height,
        "tilewidth": tw, "tileheight": th, "tilecount": count, "columns": count,
        "margin": 0, "spacing": 0, "tiles": tiles,
    }
    if offset:
        ts["tileoffset"] = {"x": offset[0], "y": offset[1]}
    return ts


def write_json(path, data):
    (OUT / path).write_text(json.dumps(data, indent=1) + "\n")


# Tops: grass ×2, dirt, stone, moss (terrain types 0, 0, 1, 2, 3), as in terrain_test.cpp.
tops = [make_top((70, 130, 60, 255), 0), make_top((80, 140, 64, 255), 1),
        make_top((140, 110, 80, 255), 2), make_top((150, 150, 160, 255), 3),
        make_top((120, 160, 90, 255), 8)]
tops_img = strip(tops)
tops_img.save(OUT / "tops.png")
write_json("tops.tsj", tileset("tops", "tops.png", tops_img, 32, 16, 5, [
    {"id": i, "properties": [prop("style", s)]}
    for i, s in enumerate(["top:0", "top:0", "top:1", "top:2", "top:3"])]))

# Cliffs: south left, middle, right, single; east the same.
cliffs = [make_cliff((110, 85, 70, 255), 4 + i, m, False) for i, m in enumerate((1, 0, 2, 3))]
cliffs += [make_cliff((110, 85, 70, 255), 9 + i, m, True) for i, m in enumerate((1, 0, 2, 3))]
cliffs_img = strip(cliffs)
cliffs_img.save(OUT / "cliffs.png")
edges = ["left", "middle", "right", "single"]
write_json("cliffs.tsj", tileset("cliffs", "cliffs.png", cliffs_img, 16, 24, 8, [
    {"id": i, "properties": [prop("style", ("southCliff:" if i < 4 else "eastCliff:") + edges[i % 4])]}
    for i in range(8)]))

# Heights: (level, terrain) per tile, and a hole. Flat diamonds shaded by level for the editor.
heights = [(0, 0), (0, 1), (1, 3), (2, 2), (3, 2), None]
height_tiles = []
for h in heights:
    shade = 40 if h is None else 90 + 40 * h[0]
    height_tiles.append(make_top((shade, shade, shade if h else 120, 255), 0))
heights_img = strip(height_tiles)
heights_img.save(OUT / "heights.png")
ht = []
for i, h in enumerate(heights):
    props = [prop("hole", True, "bool")] if h is None else [
        prop("level", h[0], "int"), prop("terrain", h[1], "int")]
    ht.append({"id": i, "properties": props})
write_json("heights.tsj", tileset("heights", "heights.png", heights_img, 32, 16, 6, ht))

# Props: a two-frame animated torch (16×16) with a collision rectangle and a zTop, and a flat rug.
# The tileset offset (8, −8) moves the images from Tiled's anchor (bottom-left corner on the
# cell diamond's left x and bottom y) to the cell's centre.
torch_a = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
torch_b = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
rug = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
for y in range(16):
    for x in range(16):
        if 6 <= x < 10 and y >= 6:
            torch_a.putpixel((x, y), (120, 80, 40, 255))
            torch_b.putpixel((x, y), (120, 80, 40, 255))
        if 5 <= x < 11 and 1 <= y < 6:
            torch_a.putpixel((x, y), (250, 200, 60, 255))
            torch_b.putpixel((x, y), (250, 120, 40, 255) if y > 2 else (0, 0, 0, 0))
        if 2 <= x < 14 and 4 <= y < 12:
            rug.putpixel((x, y), (150, 40, 50, 255))
props_img = strip([torch_a, torch_b, rug])
props_img.save(OUT / "props.png")
write_json("props.tsj", tileset("props", "props.png", props_img, 16, 16, 3, [
    {"id": 0, "properties": [prop("zTop", 12, "int")],
     "animation": [{"tileid": 0, "duration": 200}, {"tileid": 1, "duration": 200}],
     "objectgroup": {"type": "objectgroup", "name": "", "objects": [
         {"id": 1, "x": 6, "y": 12, "width": 4, "height": 4, "rotation": 0, "visible": True,
          "name": "", "type": ""}]}},
], offset=(8, -8)))


def tilesets(*names):
    out, gid = [], 1
    counts = {"heights": 6, "tops": 5, "cliffs": 8, "props": 3}
    firsts = {}
    for n in names:
        out.append({"firstgid": gid, "source": n + ".tsj"})
        firsts[n] = gid
        gid += counts[n]
    return out, firsts


def tile_layer(lid, name, cls, w, h, data, props=None):
    layer = {"id": lid, "name": name, "class": cls, "type": "tilelayer", "x": 0, "y": 0,
             "width": w, "height": h, "opacity": 1, "visible": True, "data": data}
    if props:
        layer["properties"] = props
    return layer


def object_layer(lid, name, cls, objects):
    return {"id": lid, "name": name, "class": cls, "type": "objectgroup", "x": 0, "y": 0,
            "opacity": 1, "visible": True, "draworder": "topdown", "objects": objects}


def tmap(w, h, sets, layers, next_object):
    return {"type": "map", "version": "1.10", "tiledversion": "1.12.0",
            "orientation": "isometric", "renderorder": "right-down", "infinite": False,
            "width": w, "height": h, "tilewidth": 32, "tileheight": 16,
            "nextlayerid": len(layers) + 1, "nextobjectid": next_object,
            "properties": [prop("levelHeight", 16, "int")],
            "tilesets": sets, "layers": layers}


# two_level.tmj: heights only; the terrain style comes from the tops and cliffs tilesets.
sets, first = tilesets("heights", "tops", "cliffs")
H = first["heights"]
cells = []
for y in range(10):
    for x in range(10):
        t = 0
        if y == 7:
            t = 1
        if 2 <= x <= 5 and 2 <= y <= 5:
            t = 2
        if y == 3 and x in (3, 4):
            t = 3
        if (x, y) == (7, 2):
            t = 4
        if (x, y) == (7, 7):
            t = 5
        cells.append(H + t)
write_json("two_level.tmj", tmap(10, 10, sets, [tile_layer(1, "Height", "Height", 10, 10, cells)], 1))

# features.tmj: a 4×4 map with a level-1 block at (2, 1).
sets, first = tilesets("heights", "tops", "cliffs", "props")
H, TOP, CL, PR = first["heights"], first["tops"], first["cliffs"], first["props"]
height = [H + (2 if (x, y) == (2, 1) else 0) for y in range(4) for x in range(4)]
ground = [0] * 16
ground[0] = TOP + 2  # dirt on (0, 0) instead of grass
decor = [0] * 16
decor[1 * 4 + 1] = PR + 0  # the torch on (1, 1)
decor[3 * 4 + 0] = PR + 0 | 0x80000000  # a mirrored torch on (0, 3)
rugs = [0] * 16
rugs[2 * 4 + 2] = PR + 2
faces = [0] * 16
faces[1 * 4 + 2] = CL + 3  # the block's south face painted with the single tile
objects = [
    {"id": 1, "name": "hero", "class": "Hero", "x": 8, "y": 40, "width": 0, "height": 0,
     "point": True, "rotation": 0, "visible": True,
     "properties": [prop("Body", {"radius": 3, "height": 20}, "class", "Body"),
                    prop("Animator.clip", "idle"), prop("dialogue", "intro")]},
    {"id": 2, "name": "on the block", "class": "Hero", "x": 40, "y": 24, "width": 0, "height": 0,
     "point": True, "rotation": 0, "visible": True},
    {"id": 3, "name": "door", "class": "Warp", "x": 0, "y": 0, "width": 16, "height": 16,
     "rotation": 0, "visible": True, "properties": [prop("targetMap", "two_level.tmj")]},
    {"id": 4, "name": "", "class": "Nothing", "x": 4, "y": 4, "width": 0, "height": 0,
     "point": True, "rotation": 0, "visible": True},
    {"id": 20, "name": "from_door", "class": "Spawn", "x": 40, "y": 24, "width": 0, "height": 0,
     "point": True, "rotation": 0, "visible": True},
]
collision = [
    {"id": 5, "name": "", "type": "", "x": 0, "y": 48, "width": 16, "height": 16, "rotation": 0,
     "visible": True, "properties": [prop("zTop", 8, "int")]},
    {"id": 6, "name": "", "type": "", "x": 48, "y": 48, "width": 0, "height": 0, "rotation": 0,
     "visible": True, "polyline": [{"x": 0, "y": 0}, {"x": 16, "y": 0}, {"x": 16, "y": -16}]},
]
write_json("features.tmj", tmap(4, 4, sets, [
    tile_layer(1, "Height", "Height", 4, 4, height),
    tile_layer(2, "Ground", "Ground", 4, 4, ground),
    tile_layer(3, "Rugs", "Decor", 4, 4, rugs),
    tile_layer(4, "Torches", "Decor", 4, 4, decor, [prop("surface", "billboard")]),
    tile_layer(5, "Faces", "CliffFace", 4, 4, faces, [prop("face", "south")]),
    object_layer(6, "Entities", "Entities", objects),
    object_layer(7, "Collision", "Collision", collision),
], max(o["id"] for o in objects + collision) + 1))


# warp_a.tmj and warp_b.tmj (M13.5): two flat 6×6 maps joined by warps. A has a chest (class
# Chest) and a fast-travel location; B is an indoor cellar with its own music.
def flat_map(w, h, props, objects, next_object):
    sets, first = tilesets("heights", "tops", "cliffs")
    m = tmap(w, h, sets, [tile_layer(1, "Height", "Height", w, h, [first["heights"]] * (w * h)),
                          object_layer(2, "Entities", "Entities", objects)], next_object)
    m["properties"] += props
    return m


def point(oid, name, cls, x, y, props=None):
    o = {"id": oid, "name": name, "class": cls, "x": x, "y": y, "width": 0, "height": 0,
         "point": True, "rotation": 0, "visible": True}
    if props:
        o["properties"] = props
    return o


def area(oid, name, cls, x, y, w, h, props):
    return {"id": oid, "name": name, "class": cls, "x": x, "y": y, "width": w, "height": h,
            "rotation": 0, "visible": True, "properties": props}


write_json("warp_a.tmj", flat_map(6, 6, [prop("displayName", "map.yard")], [
    point(1, "start", "Spawn", 24, 24, [prop("location", "loc.yard")]),
    point(2, "from_b", "Spawn", 40, 72),
    point(3, "chest", "Chest", 24, 64),
    area(4, "to_b", "Warp", 64, 16, 16, 16,
         [prop("targetMap", "warp_b.tmj"), prop("targetSpawn", "from_a")]),
], 5))
write_json("warp_b.tmj", flat_map(6, 6, [prop("displayName", "map.cellar"),
                                         prop("music", "music/cellar.ogg"),
                                         prop("indoor", True, "bool")], [
    point(1, "from_a", "Spawn", 24, 24),
    area(2, "to_a", "Warp", 0, 48, 16, 16,
         [prop("targetMap", "warp_a.tmj"), prop("targetSpawn", "from_b"),
          prop("transition", "none")]),
], 3))
