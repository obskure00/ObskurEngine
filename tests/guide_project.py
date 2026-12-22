"""Build and play the Markdown tutorial in a temporary directory."""
import argparse
import json
import os
from pathlib import Path
import re
from shutil import copytree
import subprocess
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]


def run(*args, success=True, stdin=None):
    process = subprocess.run(args, cwd=ROOT, input=stdin, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, encoding="utf-8",
                             errors="replace", timeout=90, check=False)
    if (process.returncode == 0) != success:
        raise AssertionError(f"{args} returned {process.returncode}\n{process.stdout}")
    return process.stdout


def exercise(bin_dir):
    ext = ".exe" if os.name == "nt" else ""
    cook = bin_dir / ("obskur_cook" + ext)
    player = bin_dir / ("obskur_player" + ext)
    text = (ROOT / "docs/guide/first-game.md").read_text(encoding="utf-8")
    blocks = re.findall(r"^### `([^`]+)`\n\n```\w+\n(.*?)^```", text, re.M | re.S)
    files = dict(blocks)
    expected = {"scripts/start.lua", "scripts/beacon.lua", "strings/game.csv", "prefabs/Beacon.json"}
    if set(files) != expected or len(blocks) != len(expected):
        raise AssertionError("The four tutorial files must be present")
    with TemporaryDirectory() as folder:
        root = Path(folder)
        game = root / "willow"
        run(cook, "new", "--title", "Willow Fen", game)
        run(cook, "validate", game)
        # Run the trusted, checked-in example with the project argument as in PowerShell.
        map_step = text.split("@'\n", 1)[1].split("\n'@ | python - $game", 1)[0]
        run(sys.executable, "-", game, stdin=map_step)
        duplicate = run(sys.executable, "-", game, stdin=map_step, success=False)
        if "already has a ferry" not in duplicate:
            raise AssertionError("Expected duplicate ferry guard")
        for name, content in files.items():
            (game / name).write_text(content, encoding="utf-8")
        run(cook, "validate", game)

        def play():
            output = run(player, game, "--engine-assets", "assets", "--hidden", "--mute",
                         "--pref-path", root / "prefs", "--steps", "300")
            if "fen: ready" not in output or "[obskur:error]" in output:
                raise AssertionError(output)
            return output

        idle = play()
        if "fen: lit" in idle or "fen: complete" in idle:
            raise AssertionError(idle)
        for first, second in (("beacon", "ferry"), ("ferry", "beacon")):
            driver = f"""
local hero = find("Player")
local sx,sy,sz = hero:position()
local lx,ly,lz = find("{first}"):position()
hero:teleport(lx,ly,lz+96)
wait_steps(3)
assert(not world.flag("fen.{first}"))
hero:teleport(sx,sy,sz)
wait_steps(3)
local function visit(name)
    local x,y,z = find(name):position()
    hero:teleport(x,y,z)
    wait_steps(8)
end
visit("{first}")
hero:teleport(sx,sy,sz)
wait_steps(3)
visit("{first}")
assert(world.flag("fen.{first}") and not world.flag("fen.done"))
visit("{second}")
assert(world.flag("fen.done"))
visit("{first}")
print("fen: route checked")
"""
            (game / "scripts/start.lua").write_text(files["scripts/start.lua"] + driver,
                                                    encoding="utf-8")
            output = play()
            if ("fen: route checked" not in output or output.count("fen: complete") != 1
                    or output.count("fen: lit") != 2):
                raise AssertionError(output)
            print(f"Willow Fen passed from {first} to {second}")


def spin(native):
    with TemporaryDirectory() as folder:
        root = Path(folder)
        game = root / "spin"
        copytree(ROOT / "tests/projects/native", game)
        prefab = game / "prefabs/Beacon.json"
        data = json.loads(prefab.read_text(encoding="utf-8"))
        for speed, expected in ((45, "22.5"), (90, "45.0")):
            if speed == 90:
                data["components"]["Spin"]["speed"] = speed
                prefab.write_text(json.dumps(data), encoding="utf-8")
            output = run(native, game, "--engine-assets", "assets", "--hidden", "--mute",
                         "--pref-path", root / "prefs", "--steps", "300")
            if ("[obskur:error]" in output or f"native: beacon spin speed {speed}" not in output
                    or f"native: beacon angle {expected}" not in output):
                raise AssertionError(output)
            print(f"Spin at {speed} degrees/s reached {expected} degrees")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bin_dir", type=Path)
    parser.add_argument("--native", type=Path, help="Also exercise the native player")
    args = parser.parse_args()
    exercise(args.bin_dir.resolve())
    if args.native:
        spin(args.native.resolve())
