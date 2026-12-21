"""Export or try a Classic actor in an isolated Millrace copy. Python 3.10+."""

import argparse
from copy import deepcopy
import json
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
RIVER = HERE.parents[1] / "games/river"
SLOTS = ("cloak", "figure", "armour", "hair", "spear", "shield")
DIRECTIONS = ("e", "ne", "n", "s", "se", "w", "nw", "sw")
POSES = ("run", "attack", "ride")


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


def write(path, data):
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8", newline="\n")


def mare():
    """Match the eight rider views. Reflect sockets and pivot along with the horse."""
    doc = read(RIVER / "sprites/rider.json")
    meta = doc["meta"]
    meta.update(image="mare.png", size=dict(w=336, h=296))
    pivot, seat = meta["slices"]
    pivot["keys"].append(dict(frame=40, bounds=dict(x=21, y=34, w=1, h=1)))
    for column, source in enumerate((0, 1, 4), start=5):
        for row in range(8):
            frame = deepcopy(doc["frames"][source * 8 + row])
            frame["frame"]["x"] = column * 42
            doc["frames"].append(frame)
            key = deepcopy(seat["keys"][source * 8 + row])
            key["frame"] = column * 8 + row
            key["bounds"]["x"] = 41 - key["bounds"]["x"]
            seat["keys"].append(key)
        for tag in meta["frameTags"][source * 4 : source * 4 + 4]:
            mirrored = tag.copy()
            mirrored["name"] = tag["name"].rsplit("_", 1)[0] + "_" + DIRECTIONS[column]
            for field in ("from", "to"):
                mirrored[field] += (column - source) * 8
            meta["frameTags"].append(mirrored)
    return doc


def validate(folder):
    """Reject incomplete or reordered grids before copying a project."""
    if read(folder / "mare.json") != mare():
        raise ValueError("Mare grid or saddle keys differ from Millrace")
    for name in ("sedge", "mounted"):
        doc = read(folder / f"{name}.json")
        meta = doc["meta"]
        if meta["image"] != name + ".png" or len(doc["frames"]) != 64:
            raise ValueError(f"{name} needs 64 frames and its own PNG")
        if tuple(layer["name"] for layer in meta["layers"]) != SLOTS:
            raise ValueError(f"{name} needs layers in this order: {SLOTS}")
        mounted = name == "mounted"
        for index, frame in enumerate(doc["frames"]):
            x, y = (index // 8, index % 8) if mounted else (index % 8, index // 8)
            if (
                frame["frame"] != dict(x=x * 42, y=y * 37, w=42, h=37)
                or frame["duration"] != 100
            ):
                raise ValueError(f"{name} has a bad frame or timing at {index}")
        slices = {s["name"]: s for s in meta["slices"]}
        if len(slices) != len(meta["slices"]):
            raise ValueError(f"{name} has duplicate slice names")
        foot = 27 if mounted else 31
        if slices["pivot"]["keys"] != [
            dict(frame=0, bounds=dict(x=20, y=foot, w=1, h=1), pivot=dict(x=0, y=0))
        ]:
            raise ValueError(f"{name} needs one fixed foot pivot at (20, {foot})")
        if mounted:
            seat = slices["attach:saddle"]
            if seat.get("data") != "saddle" or seat["keys"] != [
                dict(frame=0, bounds=dict(x=20, y=17, w=1, h=1))
            ]:
                raise ValueError("mounted needs the saddle socket at (20, 17)")
        else:
            tags = {tag["name"]: tag for tag in meta["frameTags"]}
            if len(tags) != 16 or len(meta["frameTags"]) != 16:
                raise ValueError("Expected eight run and eight attack tags")
            for d, direction in enumerate(DIRECTIONS):
                for pose, at, cues in (
                    ("run", 0, "1:foot_left 3:foot_right"),
                    ("attack", 4, "2:hitbox:on 3:hitbox:off"),
                ):
                    tag = tags[pose + "_" + direction]
                    first = d * 8 + at
                    if (
                        tag["from"],
                        tag["to"],
                        tag["direction"],
                        tag.get("data"),
                        int(tag.get("repeat", 0)),
                    ) != (first, first + 3, "forward", cues, int(pose == "attack")):
                        raise ValueError(
                            f"Bad range, events or repeat on {tag['name']}"
                        )
        for path in [
            folder / f"{name}.png",
            *([folder / "mare.png"] if mounted else []),
            *(folder / f"{s}.png" for s in SLOTS if name == "sedge"),
        ]:
            with path.open("rb") as stream:
                header = stream.read(24)
                stream.seek(-12, 2)
                end = stream.read()
            if (
                len(header) != 24
                or end != bytes.fromhex("0000000049454e44ae426082")
                or header[:8] != b"\x89PNG\r\n\x1a\n"
                or struct.unpack(">II", header[16:]) != (8 * 42, 8 * 37)
            ):
                raise ValueError(f"Incorrect sheet dimensions for {path.name}")


def export(source, output, cook, aseprite):
    # Work on copies so an interrupted export never changes the editable files.
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        for name in ("sedge", "mounted"):
            shutil.copyfile(source / f"{name}.aseprite", work / f"{name}.aseprite")

        def run(*args):
            subprocess.run(args, cwd=work, check=True, stdout=subprocess.DEVNULL)

        run(cook, "aseprite", "--aseprite", aseprite, "sedge.aseprite")
        # Keep the cook's tags and slices but pack into rows to fit a small atlas.
        grid = ("--sheet-type", "rows", "--sheet-columns", "8")
        run(aseprite, "-b", "sedge.aseprite", "--sheet", "sedge.png", *grid)
        foot = read(work / "sedge.json")
        for index, frame in enumerate(foot["frames"]):
            frame["frame"].update(x=index % 8 * 42, y=index // 8 * 37)
        foot["meta"]["size"] = dict(w=336, h=296)
        write(work / "sedge.json", foot)
        for slot in SLOTS:
            run(
                aseprite,
                "-b",
                "--layer",
                slot,
                "sedge.aseprite",
                "--sheet",
                slot + ".png",
                *grid,
            )
        shutil.copyfile(RIVER / "sprites/rider.png", work / "rider.png")
        run(aseprite, "-b", "--script", HERE / "mare.lua")
        write(work / "mare.json", mare())
        # The mounted cels are row-major. The mare addresses them by column.
        run(
            aseprite,
            "-b",
            "mounted.aseprite",
            "--sheet",
            "mounted.png",
            *grid,
            "--data",
            "mounted.json",
            "--format",
            "json-array",
            "--list-slices",
            "--list-layers",
        )
        mounted = read(work / "mounted.json")
        frames = mounted["frames"]
        mounted["frames"] = [frames[row * 8 + d] for d in range(8) for row in range(8)]
        write(work / "mounted.json", mounted)
        validate(work)
        output.mkdir(parents=True)
        for path in work.iterdir():
            if path.suffix in (".png", ".json") and path.name != "rider.png":
                shutil.copyfile(path, output / path.name)


def stage(folder, output, pose):
    if pose not in POSES:
        raise ValueError(f"Unknown pose {pose}")
    validate(folder)
    if output.resolve().is_relative_to(RIVER.resolve()):
        raise ValueError("Choose a destination outside games/river")
    shutil.copytree(RIVER, output)
    prefab = output / "prefabs/Rider.json"
    components = read(prefab)["components"]
    # A pose preview isolates one sheet from the River gameplay controller.
    components.pop("PersonalMount", None)
    components["PlayerControl"].pop("strideClip", None)
    stem = "mounted" if pose == "ride" else "sedge"
    for ext in ("json", "png"):
        name = stem + "." + ext
        shutil.copyfile(folder / name, output / "sprites" / name)
    if pose == "ride":
        for name in ("mare.json", "mare.png"):
            shutil.copyfile(folder / name, output / "sprites" / name)
        components["Animator"]["sheet"] = "../sprites/mare.json"
        components["Saddle"]["rider"] = "../sprites/mounted.json"
    else:
        del components["Saddle"]
        components["Animator"].update(sheet="../sprites/sedge.json", clip=pose)
        if pose == "run":
            components["PlayerControl"]["strideClip"] = pose
        if pose == "attack":
            # Loop the turntable only. The production attack holds its last frame.
            path = output / "sprites/sedge.json"
            doc = read(path)
            for tag in doc["meta"]["frameTags"]:
                if tag["name"].startswith("attack_"):
                    tag.pop("repeat", None)
            write(path, doc)
    write(prefab, {"components": components})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("export", "check", "preview"))
    parser.add_argument(
        "folder",
        type=Path,
        help="source folder for export/check or exported art for preview",
    )
    parser.add_argument(
        "output", type=Path, help="new output folder or existing export for check"
    )
    parser.add_argument("--pose", choices=POSES, default="run")
    parser.add_argument("--cook", type=Path)
    parser.add_argument("--aseprite", default="aseprite")
    args = parser.parse_args()
    try:
        if args.command == "preview":
            stage(args.folder, args.output, args.pose)
        else:
            if not args.cook:
                parser.error("--cook is required to export or check")
            exe = shutil.which(args.aseprite)
            if not exe:
                parser.error("Pass --aseprite with the path to the executable")
            with tempfile.TemporaryDirectory() as tmp:
                target = (
                    args.output if args.command == "export" else Path(tmp) / "fresh"
                )
                export(args.folder, target, args.cook.resolve(), Path(exe).resolve())
                if args.command == "check":
                    for path in target.iterdir():
                        if path.read_bytes() != (args.output / path.name).read_bytes():
                            raise ValueError(f"{path.name} differs from a fresh export")
        print(f"{args.command} OK  {args.output}")
    except (
        OSError,
        ValueError,
        TypeError,
        AttributeError,
        KeyError,
        IndexError,
        subprocess.CalledProcessError,
    ) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
