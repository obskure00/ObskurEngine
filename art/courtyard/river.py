"""Export a fresh river study. Never overwrite a designer's edited map."""

import argparse
import json
import shutil
from pathlib import Path
from random import Random

from PIL import Image, ImageDraw

from draw import GAME, CLASSIC, render


def read(path):
    return json.loads(path.read_text(encoding="utf8"))


def write(path, data):
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf8")


def prop(name, kind, value):
    return dict(name=name, type=kind, value=value)


def palette(root, art):
    # Height markers, four open water tops and the full set of grass/path joins.
    maps = root / "maps"
    height = read(GAME / "maps/heights.tsj")
    height["tiles"][0]["properties"][1]["value"] = 2
    water = Image.new("RGBA", (128, 16))
    rng = Random(205)
    for x in range(128):
        for y in range(16):
            if art["tops"].getpixel((x, y))[3]:
                tint = (y * 13 + (x // 6) * 3 + rng.randrange(3)) % 17
                water.putpixel(
                    (x, y),
                    [(30, 53, 76), (34, 68, 87), (43, 87, 105), (93, 151, 158)][
                        min(tint // 6, 2) if tint != 16 else 3
                    ],
                )
    art["heights"].paste(water.crop((0, 0, 32, 16)))
    art["heights"].save(maps / "heights.png")
    write(maps / "heights.tsj", height)
    for name in ("tops", "cliffs"):
        art[name].save(maps / (name + ".png"))
        shutil.copyfile(GAME / "maps" / (name + ".tsj"), maps / (name + ".tsj"))
    sheet = Image.new("RGBA", (512, 64))
    sheet.paste(water)
    tiles = [
        dict(
            id=i,
            properties=[prop("style", "string", "top:2"), prop("water", "bool", True)],
        )
        for i in range(4)
    ]
    for edge in range(16):
        for corner in range(16):
            if not edge | corner or corner & (edge | (edge >> 1) | ((edge & 1) << 3)):
                continue
            index = len(tiles)
            tiles.append(
                dict(
                    id=index,
                    properties=[prop("style", "string", f"blend:0/1/{edge}/{corner}")],
                )
            )
            patch = art["tops"].crop((0, 0, 32, 16))
            for x in range(32):
                for y in range(16):
                    if not patch.getpixel((x, y))[3]:
                        continue
                    u, v = y + 0.5 + (x - 15.5) / 2, y + 0.5 - (x - 15.5) / 2
                    d = (v, 16 - u, 16 - v, u)
                    if any(
                        (edge & (1 << i) and d[i] < rng.uniform(1, 4))
                        or (
                            corner & (1 << i)
                            and d[i] + d[(i + 1) % 4] < rng.uniform(3, 6)
                        )
                        for i in range(4)
                    ):
                        patch.putpixel((x, y), art["tops"].getpixel((x + 128, y)))
            sheet.paste(patch, (index % 16 * 32, index // 16 * 16))
    assert len(tiles) == 50
    sheet.save(maps / "bank.png")
    info = read(maps / "tops.tsj")
    info.update(
        name="bank",
        image="bank.png",
        imagewidth=512,
        imageheight=64,
        columns=16,
        tilecount=64,
        tiles=tiles,
    )
    write(maps / "bank.tsj", info)


def cascade(root):
    # Shear the crest along the south cliff. Each strand runs down to a broken foam lip.
    sheet = Image.new("RGBA", (32 * 6, 36))
    pen = ImageDraw.Draw(sheet)
    for phase in range(6):
        rng = Random(207)
        for x in range(3, 29):
            u = phase * 32 + x
            top = x // 2 + 1
            start = rng.randrange(12)
            for y in range(18):
                streak = (y + start - 2 * phase) % 12
                colour = ["#244467", "#387291", "#54a1b7", "#85c8cd", "#d2f3df"][
                    min(
                        4,
                        int(streak < 4)
                        + int(streak == 0)
                        + int(x % 6 < 3)
                        + int(y < 2),
                    )
                ]
                pen.point((u, top + y), colour)
            y = top + 17 + ((start + phase) % 3)
            pen.line((u - 1, y, u + 1, y), "#addbd6")
            if x % 3 == 0:
                pen.point((u - 2, y - 3 - (start + phase) % 4), "#edf6dc")
    sheet.save(root / "sprites/falls.png")
    meta = read(GAME / "sprites/ember.json")["meta"]
    meta.update(
        image="falls.png",
        size=dict(w=192, h=36),
        frameTags=[dict(name="pour", **{"from": 0}, to=5, direction="forward")],
        slices=meta["slices"][:1],
    )
    meta["slices"][0]["keys"][0]["bounds"].update(x=16, y=26)
    frames = [
        dict(frame=dict(x=i * 32, y=0, w=32, h=36), duration=100) for i in range(6)
    ]
    write(root / "sprites/falls.json", dict(frames=frames, meta=meta))
    write(
        root / "prefabs/Falls.json",
        dict(
            components=dict(
                Sprite={}, Animator=dict(sheet="../sprites/falls.json", clip="pour")
            )
        ),
    )


def export(root):
    root.mkdir()
    for name in ("maps", "prefabs", "sprites", "environments"):
        (root / name).mkdir()
    art = render(1, CLASSIC)
    art["tree"] = render(1, dict(CLASSIC, bloom="182433 21353b 335644 73824b cbb567"))[
        "tree"
    ]
    palette(root, art)
    cascade(root)
    for name in ("Rider", "Tree", "Chapel", "Heather", "Lantern", "Stone", "DoorGlow"):
        item = read(GAME / "prefabs" / (name + ".json"))
        c = item["components"]
        if "Sprite" in c:
            art[name.lower()].save(root / "sprites" / (name.lower() + ".png"))
        if name == "Rider":
            c["RevealFocus"] = dict(radius=31, height=16, strength=0.93)
        if name == "Tree":
            c["Sprite"].update(reveal=True, sway=2, reflect=True)
        if name == "Heather":
            c["Sprite"]["sway"] = 1
        if name == "Lantern":
            c["Sprite"]["reflect"] = True
        write(root / "prefabs" / (name + ".json"), item)
    for name in ("daylight", "orchard-dusk"):
        env = read(GAME.parents[1] / "assets/environments" / (name + ".json"))
        if name == "orchard-dusk":
            env.update(ambient=1.04, exposure=0.45)
        env.update(
            windX=7,
            windY=1,
            windGust=0.65,
            waterColor="#32708c",
            reflectStrength=0.83,
            rippleAmplitude=1,
        )
        write(root / "environments" / ("river-" + name + ".json"), env)
    manifest = read(GAME / "game.json")
    manifest.update(
        title="Cinder Orchard - Millrace",
        startMap="maps/river.tmj",
        environment="environments/river-orchard-dusk.json",
        terrainSeed=205,
    )
    write(root / "game.json", manifest)
    m = read(GAME / "maps/garden.tmj")
    m["tilesets"].append(dict(firstgid=20, source="bank.tsj"))
    height, entities = m["layers"]
    height["data"] = [
        (
            1
            if y >= 12
            else 3 if (y == 10 and 4 <= x <= 13) or (x == 12 and 8 <= y < 10) else 2
        )
        for y in range(20)
        for x in range(20)
    ]
    objects = []

    def place(kind, x, y, z=None):
        i = len(objects) + 1
        o = dict(
            id=i,
            type=kind,
            name="start" if kind == "Spawn" else kind + str(i),
            x=x,
            y=y,
            point=True,
            visible=True,
        )
        if z is not None:
            o["properties"] = [prop("z", "int", z)]
        objects.append(o)

    place("Spawn", 120, 168)
    place("Chapel", 202, 130)
    place("DoorGlow", 196, 133, 33)
    place("Falls", 200, 194, 0)
    for x in (119, 155, 222):
        place("Lantern", x, 189)
        place("DoorGlow", x, 189, 29)
    for x, y in ((92, 129), (154, 116), (236, 106), (174, 191), (274, 190)):
        place("Tree", x, y)
    for x, y in (
        (98, 152),
        (134, 139),
        (167, 130),
        (181, 147),
        (217, 148),
        (240, 158),
        (135, 186),
        (187, 189),
        (217, 185),
        (95, 178),
        (112, 126),
        (128, 118),
    ):
        place("Heather", x, y)
    for x, y in (
        (189, 199),
        (216, 203),
        (159, 207),
        (118, 157),
        (210, 143),
        (98, 188),
        (223, 174),
    ):
        place("Stone", x, y)
    entities["objects"] = objects
    m["nextobjectid"] = len(objects) + 1
    write(root / "maps/river.tmj", m)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    export(parser.parse_args().directory)
