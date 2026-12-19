"""Export or try a Classic actor in an isolated Millrace copy. Python 3.10+."""

import argparse
import json
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
RIVER = HERE.parents[1] / "games/river"
SLOTS = ("cloak", "figure", "armour", "hair", "spear", "shield")
DIRECTIONS = ("e", "ne", "n", "s", "se")
POSES = ("run", "attack", "ride")


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


def write(path, data):
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8", newline="\n")


def validate(folder):
    """Reject incomplete or reordered grids before copying a project."""
    for name in ("sedge", "mounted"):
        doc = read(folder / f"{name}.json")
        meta = doc["meta"]
        if meta["image"] != name + ".png" or len(doc["frames"]) != 40:
            raise ValueError(f"{name} needs 40 frames and its own PNG")
        if tuple(layer["name"] for layer in meta["layers"]) != SLOTS:
            raise ValueError(f"{name} needs layers in this order: {SLOTS}")
        columns = 5 if name == "mounted" else 40
        for index, frame in enumerate(doc["frames"]):
            x, y = (index // 8, index % 8) if columns == 5 else (index, 0)
            if (
                frame["frame"] != dict(x=x * 42, y=y * 37, w=42, h=37)
                or frame["duration"] != 100
            ):
                raise ValueError(f"{name} has a bad frame or timing at {index}")
        slices = {s["name"]: s for s in meta["slices"]}
        if len(slices) != len(meta["slices"]):
            raise ValueError(f"{name} has duplicate slice names")
        foot = 27 if columns == 5 else 31
        if slices["pivot"]["keys"] != [
            dict(frame=0, bounds=dict(x=20, y=foot, w=1, h=1), pivot=dict(x=0, y=0))
        ]:
            raise ValueError(f"{name} needs one fixed foot pivot at (20, {foot})")
        if columns == 5:
            seat = slices["attach:saddle"]
            if seat.get("data") != "saddle" or seat["keys"] != [
                dict(frame=0, bounds=dict(x=20, y=17, w=1, h=1))
            ]:
                raise ValueError("mounted needs the saddle socket at (20, 17)")
        else:
            tags = {tag["name"]: tag for tag in meta["frameTags"]}
            if len(tags) != 10 or len(meta["frameTags"]) != 10:
                raise ValueError("Expected five run and five attack tags")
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
                or struct.unpack(">II", header[16:])
                != (columns * 42, 40 // columns * 37)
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
        for slot in SLOTS:
            run(
                aseprite,
                "-b",
                "--layer",
                slot,
                "sedge.aseprite",
                "--sheet",
                slot + ".png",
                "--sheet-type",
                "horizontal",
            )
        # Aseprite's row packer is row-major. The mare's sheet is column-major.
        # Keep the five-column pixels intact and transpose only the frame records.
        run(
            aseprite,
            "-b",
            "mounted.aseprite",
            "--sheet",
            "mounted.png",
            "--sheet-type",
            "rows",
            "--sheet-columns",
            "5",
            "--data",
            "mounted.json",
            "--format",
            "json-array",
            "--list-slices",
            "--list-layers",
        )
        mounted = read(work / "mounted.json")
        frames = mounted["frames"]
        mounted["frames"] = [frames[row * 5 + d] for d in range(5) for row in range(8)]
        write(work / "mounted.json", mounted)
        validate(work)
        output.mkdir(parents=True)
        for path in work.iterdir():
            if path.suffix in (".png", ".json"):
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
    stem = "mounted" if pose == "ride" else "sedge"
    for ext in ("json", "png"):
        name = stem + "." + ext
        shutil.copyfile(folder / name, output / "sprites" / name)
    if pose == "ride":
        components["Saddle"]["rider"] = "../sprites/mounted.json"
    else:
        del components["Saddle"]
        components["Animator"].update(sheet="../sprites/sedge.json", clip=pose)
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
