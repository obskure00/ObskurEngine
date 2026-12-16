#!/usr/bin/env python3
"""Builds the sample game projects of roadmap M11.1 (ARCHITECTURE.md §16.1).

minimal/ runs in the prebuilt obskur_player: one map, one player prefab, Lua scripts, no C++.
native/ is the same game with a native module (native/module.cpp) that adds a component and a
system; CI builds its own player (native_player) and runs it. The maps reuse the two-level
terrain of tests/fixtures/tiled. Run from the repository root:

    python3 tests/projects/make_projects.py
"""
import json
import shutil
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
FIXTURES = HERE.parent / "fixtures" / "tiled"


def write_json(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2) + "\n")


def obj(oid, cls, name, cell):
    # Tiled isometric object positions are in tile-height units along both map axes.
    return {"id": oid, "name": name, "type": cls, "x": (cell[0] + 0.5) * 16,
            "y": (cell[1] + 0.5) * 16, "width": 0, "height": 0, "rotation": 0,
            "visible": True, "point": True}


def player_png(path, colour):
    img = Image.new("RGBA", (8, 16), (0, 0, 0, 0))
    for y in range(16):
        for x in range(8):
            if 1 <= x <= 6 and y >= 4 or 2 <= x <= 5 and y < 4:
                img.putpixel((x, y), colour if y >= 4 else (240, 210, 170, 255))
    path.parent.mkdir(parents=True, exist_ok=True)
    img.save(path)


def project(folder, title, beacon_components, beacon_script):
    root = HERE / folder
    maps = root / "maps"
    maps.mkdir(parents=True, exist_ok=True)
    for name in ("heights", "tops", "cliffs"):
        for ext in ("tsj", "png"):
            shutil.copy(FIXTURES / f"{name}.{ext}", maps / f"{name}.{ext}")
    m = json.loads((FIXTURES / "two_level.tmj").read_text())
    m["layers"].append({
        "id": 2, "name": "Entities", "class": "Entities", "type": "objectgroup",
        "x": 0, "y": 0, "opacity": 1, "visible": True, "draworder": "topdown",
        "objects": [obj(1, "Spawn", "start", (2, 7)), obj(2, "Beacon", "beacon", (4, 6))],
    })
    m["nextlayerid"], m["nextobjectid"] = 3, 3
    write_json(maps / "start.tmj", m)
    player_png(root / "sprites" / "player.png", (70, 110, 200, 255))
    write_json(root / "prefabs" / "Player.json", {"components": {
        "Sprite": {"image": "../sprites/player.png", "pivot": [4, 15]},
        "Body": {"radius": 3, "height": 16},
        "PlayerControl": {},
        "Script": {"path": "scripts/player.lua"},
    }})
    write_json(root / "prefabs" / "Beacon.json", {"components": {
        **beacon_components, "Script": {"path": "scripts/beacon.lua"}}})
    write_json(root / "game.json", {
        "title": title, "version": "0.1.0", "resolution": [240, 135],
        "startMap": "maps/start.tmj", "startSpawn": "start", "player": "prefabs/Player.json",
        "startScript": "scripts/start.lua",
    })
    scripts = root / "scripts"
    scripts.mkdir(parents=True, exist_ok=True)
    tag = folder
    (scripts / "player.lua").write_text(f'''-- The player's script: says where it starts.
function on_spawn(self)
  local x, y = self:position()
  print(string.format("{tag}: player ready at %.0f %.0f", x, y))
end
''')
    (scripts / "beacon.lua").write_text(beacon_script)
    (scripts / "start.lua").write_text(f'''-- The start script (game.json "startScript"): a one-line intro.
say("{title}", 0.5)
print("{tag}: intro done")
''')


LIGHT = {"Light": {"color": "#ffc070", "intensity": 1.2, "radius": 40}}
project("minimal", "Minimal", LIGHT, '''-- The beacon pulses its light.
t = 0
function on_spawn(self) print("minimal: beacon lit") end
function on_update(self, dt)
  t = t + dt
  self.Light.intensity = 1.0 + 0.4 * math.sin(t * 3)
end
''')
project("native", "Native", {**LIGHT, "Spin": {"speed": 45}}, '''-- The beacon reads the native module's Spin component through meta.
function on_spawn(self) print("native: beacon spin speed " .. self.Spin.speed) end
function on_update(self)
  if scene.step() == 30 then print(string.format("native: beacon angle %.1f", self.Spin.angle)) end
end
''')
