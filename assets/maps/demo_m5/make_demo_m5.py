#!/usr/bin/env python3
"""Builds the demo_m5 map (roadmap M5.8): the demo_m4 map at night, with a `Lights` layer that
puts a flickering point light on each torch tile. It reuses demo_m4's tilesets in place, so edits
to them show up in both demos. Run from the repository root:

    python3 assets/maps/demo_m5/make_demo_m5.py

The file is meant to be edited in Tiled from here on; rerunning the script overwrites it.
"""
import json
from pathlib import Path

OUT = Path(__file__).resolve().parent
SRC = OUT.parent / "demo_m4" / "demo_m4.tmj"

m = json.loads(SRC.read_text())
for ts in m["tilesets"]:
    ts["source"] = "../demo_m4/" + ts["source"]

torches = next(l for l in m["layers"] if l["name"] == "Torches")
w = torches["width"]
lights = []
next_id = m["nextobjectid"]
for i, gid in enumerate(torches["data"]):
    if not gid:
        continue
    cx, cy = i % w, i // w
    lights.append(
        {
            "id": next_id,
            "name": f"torch light {len(lights) + 1}",
            "type": "",
            "x": (cx + 0.5) * 16,
            "y": (cy + 0.5) * 16,
            "width": 0,
            "height": 0,
            "rotation": 0,
            "visible": True,
            "point": True,
            "properties": [
                {"name": "color", "type": "color", "value": "#ffffa050"},
                {"name": "radius", "type": "float", "value": 72},
                {"name": "intensity", "type": "float", "value": 2.2},
                {"name": "flicker", "type": "float", "value": 0.25},
                {"name": "height", "type": "float", "value": 14},
            ],
        }
    )
    next_id += 1
m["layers"].append(
    {
        "id": m["nextlayerid"],
        "name": "Lights",
        "class": "Lights",
        "type": "objectgroup",
        "draworder": "topdown",
        "objects": lights,
        "opacity": 1,
        "visible": True,
        "x": 0,
        "y": 0,
    }
)
m["nextlayerid"] += 1
m["nextobjectid"] = next_id
(OUT / "demo_m5.tmj").write_text(json.dumps(m, indent=1) + "\n")
print(f"wrote demo_m5.tmj with {len(lights)} torch lights")
