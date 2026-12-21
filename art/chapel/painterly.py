"""Stage a playable Painterly project with the standard library, or rebuild the art."""

import argparse
import json
from pathlib import Path
import shutil
import tempfile

HERE = Path(__file__).resolve().parent
BASE = HERE.parents[1] / "games/chapel"
ART = HERE / "painterly"


def stage(destination):
    target = destination.resolve()
    if any(target == root or root in target.parents for root in (BASE, ART)):
        raise ValueError("Choose a fresh folder outside the source projects")
    shutil.copytree(BASE, target)
    shutil.copytree(ART, target, dirs_exist_ok=True)


def read(path):
    return json.loads(path.read_text(encoding="utf8"))


def save(path, data):
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf8")


def scale(rect):
    for key in ("x", "y", "w", "h"):
        if key in rect:
            rect[key] *= 4


def metadata(root):
    manifest = read(BASE / "game.json")
    manifest.update(resolution=[640, 360], artPixelsPerUnit=4)
    save(root / "game.json", manifest)
    env = read(BASE / "evening.json")
    env.update(
        skyColor="#acbdfe",
        groundColor="#928ca7",
        ambient=1.06,
        lightBands=24,
        windX=6,
        windY=-2,
        windGust=0.45,
        fogHeight=33,
        fogDensity=0.045,
        fogNoise=0.5,
        fogCap=0.12,
        fogColor="#8984b5",
        waterColor="#304f75",
        rippleAmplitude=2,
        reflectStrength=0.65,
        bloomIntensity=0.68,
        bloomCap=0.11,
        exposure=0.48,
    )
    save(root / "evening.json", env)
    for path in (BASE / "maps").glob("*.tsj"):
        data = read(path)
        for key in ("tilewidth", "tileheight", "imagewidth", "imageheight"):
            data[key] *= 4
        if path.stem == "heights":
            # The low perimeter is water. Keep the same elevation and ledges.
            for prop in data["tiles"][0]["properties"]:
                if prop["name"] == "terrain":
                    prop["value"] = 2
        save(root / "maps" / path.name, data)
    for path in (BASE / "prefabs").glob("*.json"):
        data = read(path)
        c = data["components"]
        for name in ("Sprite", "LightSprite"):
            sprite = c.get(name, {})
            for key in ("pivot", "srcPos", "srcSize"):
                if key in sprite:
                    sprite[key] = [v * 4 for v in sprite[key]]
        if path.stem in ("EmberTree", "Scribe", "Challenge"):
            c["Backdrop"] = dict(
                image="../sprites/shore.png", parallax=[0.14, 0.1], repeatY=True
            )
        if path.stem == "EmberTree":
            c["ParticleEmitter"] = dict(
                rate=8,
                burst=24,
                maxParticles=60,
                lifetime=4,
                lifetimeJitter=0.9,
                offset=[0, 0, 41],
                area=[21, 17, 7],
                velocity=[2, -3, -6],
                velocityJitter=[3, 4, 3],
                gravity=-4,
                wind=0.6,
                flutter=2.5,
                dieOnGround=True,
                pixelSize=[6, 3],
                color="#ffe3bd",
                colorEnd="#bf5162",
                seed=273,
            )
        if path.stem == "Ash":
            c["Sprite"].update(sway=2, reflect=True)
        if data != read(path):
            save(root / "prefabs" / path.name, data)
    for path in (BASE / "sprites").glob("*.json"):
        data = read(path)
        for frame in data["frames"]:
            for key in ("frame", "spriteSourceSize", "sourceSize"):
                scale(frame.get(key, {}))
        meta = data["meta"]
        scale(meta["size"])
        for item in meta["slices"]:
            for key in item["keys"]:
                scale(key["bounds"])
                scale(key.get("pivot", {}))
        save(root / "sprites" / path.name, data)


def export(root):
    from paint import draw

    root.mkdir()
    for name in ("maps", "sprites", "prefabs", "ui"):
        (root / name).mkdir()
    metadata(root)
    draw(BASE, root)


def check():
    from PIL import Image

    with tempfile.TemporaryDirectory() as temp:
        out = Path(temp) / "paint"
        export(out)
        files = lambda directory: {
            p.relative_to(directory) for p in directory.rglob("*") if p.is_file()
        }
        if files(out) != files(ART):
            raise SystemExit(f"Different file list: {files(out) ^ files(ART)}")
        for rel in files(out):
            if rel.suffix == ".png":
                with Image.open(out / rel) as a, Image.open(ART / rel) as b:
                    same = (
                        a.size == b.size
                        and a.convert("RGBA").tobytes() == b.convert("RGBA").tobytes()
                    )
            else:
                same = (out / rel).read_bytes() == (ART / rel).read_bytes()
            if not same:
                raise SystemExit(f"Stale export: {rel}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--stage", type=Path)
    mode.add_argument("--export", type=Path)
    mode.add_argument("--check", action="store_true")
    args = parser.parse_args()
    if args.check:
        check()
    elif args.stage:
        stage(args.stage)
    else:
        export(args.export)
