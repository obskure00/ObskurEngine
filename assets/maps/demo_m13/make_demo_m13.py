#!/usr/bin/env python3
"""Builds the demo_m13 dungeon (roadmap M13.7): two maps joined by stairs, on demo_m4's tilesets.

crypt_upper.tmj: a hall with a raised gallery (level 1) reached by a ramp. A skeleton patrols
from the hall up the ramp onto the gallery and back (its waypoints are in the demo); two more
guard the gallery. Stairs in the south-east corner lead down.
crypt_lower.tmj: an indoor vault with the warden (a boss) on a dais, and the stairs back up.
Spawners never respawn, so a cleared dungeon stays cleared. Run from the repository root:

    python3 assets/maps/demo_m13/make_demo_m13.py

The files are meant to be edited in Tiled from here on; rerunning the script overwrites them.
"""
import json
from pathlib import Path

OUT = Path(__file__).resolve().parent
T = 16

# demo_m4's height tiles (heights.tsj, firstgid 1): grass, dirt, plateau (1), stone (2),
# dirt ramp north, hole.
DIRT, PLATEAU, STONE, RAMP_N, HOLE = 2, 3, 4, 5, 6


def prop(name, value, kind="string"):
    return {"name": name, "type": kind, "value": value}


def point(oid, name, cls, cx, cy, props=None):
    o = {"id": oid, "name": name, "class": cls, "x": cx * T, "y": cy * T, "width": 0,
         "height": 0, "point": True, "rotation": 0, "visible": True}
    if props:
        o["properties"] = props
    return o


def area(oid, name, cls, cx, cy, w, h, props):
    return {"id": oid, "name": name, "class": cls, "x": cx * T, "y": cy * T, "width": w * T,
            "height": h * T, "rotation": 0, "visible": True, "properties": props}


def spawner(oid, name, cx, cy, enemy, count, props=()):
    return point(oid, name, "Spawner", cx, cy, [
        prop("Spawner.enemy", enemy), prop("Spawner.count", count, "int"),
        prop("Spawner.respawn", "never"), prop("Spawner.radius", 12, "float"), *props])


def write_map(name, w, h, cells, props, objects):
    m = {"type": "map", "version": "1.10", "tiledversion": "1.12.0",
         "orientation": "isometric", "renderorder": "right-down", "infinite": False,
         "width": w, "height": h, "tilewidth": 32, "tileheight": 16,
         "nextlayerid": 3, "nextobjectid": max(o["id"] for o in objects) + 1,
         "properties": [prop("levelHeight", 16, "int")] + props,
         "tilesets": [{"firstgid": 1, "source": "../demo_m4/heights.tsj"},
                      {"firstgid": 7, "source": "../demo_m4/terrain.tsj"}],
         "layers": [
             {"id": 1, "name": "Height", "class": "Height", "type": "tilelayer", "x": 0, "y": 0,
              "width": w, "height": h, "opacity": 1, "visible": True, "data": cells},
             {"id": 2, "name": "Entities", "class": "Entities", "type": "objectgroup", "x": 0,
              "y": 0, "opacity": 1, "visible": True, "draworder": "topdown",
              "objects": objects}]}
    (OUT / name).write_text(json.dumps(m, indent=1) + "\n")


# The upper hall: 18 × 14, the gallery on x 9..15, y 1..4, its ramp at (11, 5).
W, H = 18, 14
cells = []
for y in range(H):
    for x in range(W):
        t = DIRT
        if 9 <= x <= 15 and 1 <= y <= 4:
            t = PLATEAU
        if (x, y) == (11, 5):
            t = RAMP_N
        if x in (0, W - 1) and y in (0, H - 1):
            t = HOLE  # broken corners
        cells.append(t)
write_map("crypt_upper.tmj", W, H, cells, [prop("displayName", "Crypt, upper hall")], [
    point(1, "start", "Spawn", 2.5, 10.5, [prop("location", "Crypt gate")]),
    point(2, "from_lower", "Spawn", 13.5, 10.5),
    spawner(3, "patrol", 5.5, 9.5, "skeleton_patrol", 1),
    spawner(4, "gallery", 13.5, 2.5, "skeleton", 2),
    area(5, "stairs_down", "Warp", 15, 10, 2, 2,
         [prop("targetMap", "crypt_lower.tmj"), prop("targetSpawn", "from_upper")]),
])

# The vault: 14 × 14, indoor, a stone dais (level 2) at x 8..10, y 8..10 with the boss before it.
W, H = 14, 14
cells = []
for y in range(H):
    for x in range(W):
        t = DIRT
        if 9 <= x <= 11 and 9 <= y <= 11:
            t = STONE
        cells.append(t)
write_map("crypt_lower.tmj", W, H, cells,
          [prop("displayName", "Crypt, vault"), prop("indoor", True, "bool")], [
    point(1, "from_upper", "Spawn", 3.5, 3.5),
    spawner(2, "warden", 7.5, 7.5, "warden", 1),
    area(3, "stairs_up", "Warp", 0, 0, 2, 2,
         [prop("targetMap", "crypt_upper.tmj"), prop("targetSpawn", "from_lower")]),
])
print("wrote crypt_upper.tmj and crypt_lower.tmj")
