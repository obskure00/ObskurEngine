"""Export a fresh river study. Never overwrite a designer's edited map."""

import argparse
import json
import shutil
from pathlib import Path
from random import Random

from PIL import Image, ImageDraw

from draw import GAME, CLASSIC, Canvas, render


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


def riding_pose(direction, step, shift_x, shift_y, seated):
    """Three-quarter and end views of the bay mare. Near limbs overlap the saddle."""
    c = Canvas((42, 37), 1, direction)
    ink, shade, bay, rim, light = ["#" + v for v in CLASSIC["wood"].split()]
    steel, glint, gold = "#625665", "#d2b29a", "#ffd66b"
    away = direction.startswith("n")
    side = direction.endswith("e")
    dx = 7 if side else 0
    dy = (-3 if away else 3) if side else (-5 if away else 5)
    # Both pairs of feet share the same ground diamond even as the head changes ends.
    for sign in (-1, 1):
        for offset in (-4, 4):
            x = 20 + sign * dx + offset
            y = 30 + sign * dy + (1 if offset < 0 and side else 0)
            hip = x
            reach = step if sign * offset > 0 else -step
            x += reach * (2 if side else 1)
            y += reach * (1 if side else 2) * (-1 if away else 1)
            y = min(y, 35)
            c.line(ink, (hip, 20 + sign * dy), (x - 1, y - 4), (x, y), width=3)
            c.line(rim if sign * dy > 0 else shade, (x - 1, y - 7), (x - 1, y - 4))
            c.line("#131326", (x - 1, y), (x + 1, y))

    def head():
        x, y = 20 + dx + (4 if side else 0), 15 + dy
        c.poly(
            ink,
            (x - 5, y + 7),
            (x - 4, y - 5),
            (x - 1, y - 2),
            (x + 3, y - 5),
            (x + 4, y + 6),
            (x + 2, y + 9),
            (x - 2, y + 9),
        )
        c.poly(bay, (x - 3, y), (x, y - 2), (x + 3, y), (x + 2, y + 6), (x - 2, y + 6))
        if away:
            c.line(shade, (x, y - 2), (x - 2, y + 6), (20 + dx, 21 + dy), width=3)
            c.line(rim, (x + 2, y - 2), (x + 3, y + 1))
        else:
            c.line(light, (x, y - 1), (x, y + 4))
            for k in (-2, 2):
                c.pen.point((x + k, y + 1), ink)
                c.pen.point((x + k, y + 6), shade)
            c.line(gold, (x - 3, y + 4), (x + 3, y + 4))

    if away:
        head()
    for sign in (1, -1) if away else (-1, 1):
        x, y = 20 + sign * dx, 21 + sign * dy
        c.oval(ink, x, y, 7, 6)
        c.oval(bay, x - 1, y - 1, 5, 4)
        c.oval(rim, x - 3, y - 3, 2, 1)
    if away or side:
        x = 20 - dx
        c.line(ink, (x, 20 - dy), (x - 2, 25 - dy), (x - 5, 29 - dy), width=3)
        c.line(shade, (x, 20 - dy), (x - 2, 25 - dy))
    c.poly("#29192f", (12, 16), (27, 16), (26, 24), (14, 24))
    c.line(gold, (13, 21), (20, 23), (26, 21))
    mare = c.image
    c = Canvas((42, 37), 1, "knight")
    for k in (-1, 1):
        c.line(ink, (20 + k * 4, 15), (20 + k * 7, 19), (20 + k * 7, 24), width=3)
        c.line(steel, (20 + k * 6, 18), (20 + k * 7, 21))
        c.line(glint, (20 + k * 6, 23), (20 + k * 8, 23))
    c.oval("#211f31", 20, 13, 6, 6)
    c.line(steel, (16, 10), (19, 14), (24, 10), width=2)
    if away or side:
        end = 20 - (12 if side else 2)
        c.poly("#591836", (16, 8), (24, 9), (end + 5, 20), (end - 4, 17), (end, 14))
        c.line("#cf4148", (16, 9), (end, 15), (end - 4, 17), width=2)
        c.line("#e89666", (23, 10), (end + 5, 20), (end - 3, 17))
    c.oval("#211f31", 20, 6, 4, 4)
    c.poly(steel, (16, 6), (18, 3), (22, 3), (24, 7), (20, 9))
    c.line(glint, (17, 5), (19, 3), (22, 3))
    if not away:
        c.line(ink, (18, 6), (23, 6))
        c.line(gold, (20, 6), (22, 6))
        c.line(gold, (15, 13), (20, 16), (26, 14))
    c.line("#b02d43", (20, 3), (17, 1), (13, 2), width=2)
    knight = c.image
    if not away:
        # The near bridle passes in front of the seated rider.
        c = Canvas((42, 37), 1, "bridle")
        head()
        mare.alpha_composite(c.image)
        if seated:
            knight.paste(
                (0, 0, 0, 0), (-shift_x, -shift_y, 42 - shift_x, 37 - shift_y), c.image
            )
    return mare, knight


def rider_sheet(root):
    """The Animator addresses both canvases with the same frame and mirror."""
    frames, tags, keys = [], [], []
    horse, rider = [Image.new("RGBA", (210, 296)) for _ in range(2)]

    def key(frame, x, y):
        return dict(frame=frame, bounds=dict(x=x, y=y, w=1, h=1))

    # Ride, shift weight onto the near stirrup, slide down and plant the feet.
    # Mount uses the same three in-betweens in reverse order.
    offsets = [(0, 0), (0, 1), (0, 0), (0, 1), (-3, -1), (-7, 1), (-12, 5), (-14, 9)]
    east = {step: render(1, CLASSIC, saddle_step=step) for step in (0, -1, 1)}
    for i, d in enumerate(("e", "ne", "n", "s", "se")):
        start = len(frames)
        for tag, lo, hi, play, repeat, cues in (
            ("ride", 0, 3, "forward", 0, "1:stride_left 3:stride_right"),
            ("dismount", 4, 6, "forward", 1, ""),
            ("mount", 4, 6, "reverse", 1, ""),
            ("beside", 7, 7, "forward", 0, ""),
        ):
            tags.append(
                {
                    "name": tag + "_" + d,
                    "from": start + lo,
                    "to": start + hi,
                    "direction": play,
                    "repeat": repeat,
                    "data": cues,
                }
            )
        for row, (dx, dy) in enumerate(offsets):
            x, y = i * 42, row * 37
            step = 1 if row == 1 else -1 if row == 3 else 0
            if d == "e":
                mount, knight = east[step]["rider"], east[step]["knight"]
            else:
                mount, knight = riding_pose(d, step, dx, dy, row < 6)
            if row >= 6:
                # The standing pose straightens the legs, keeping the coat and helm.
                knight = knight.copy()
                pen = ImageDraw.Draw(knight)
                pen.rectangle((0, 21, 41, 36), fill=(0, 0, 0, 0))
                for k in (-1, 1):
                    knee = 20 + 3 * k
                    pen.line(
                        [(20 + 2 * k, 18), (knee, 24), (knee, 27)], "#211f31", width=4
                    )
                    pen.line([(knee - 1, 21), (knee - 1, 25)], "#998082")
                    pen.line([(knee, 27), (knee + 2 * k, 27)], "#131326", width=2)
                pen.polygon([(15, 15), (24, 15), (26, 21), (14, 21)], "#591836")
                pen.line([(15, 16), (24, 16)], "#ffd66b")
            horse.paste(mount, (x, y))
            rider.paste(knight, (x, y))
            keys.append(key(len(frames), 20 + dx, 17 + dy))
            frames.append(dict(frame=dict(x=x, y=y, w=42, h=37), duration=100))
    for name, sheet, foot, sockets in (
        ("rider", horse, 34, keys),
        ("knight", rider, 27, [key(0, 20, 17)]),
    ):
        meta = read(GAME / "sprites/ember.json")["meta"]
        meta.update(
            image=name + ".png",
            size=dict(w=210, h=296),
            frameTags=tags if name == "rider" else [],
            slices=[
                dict(name="pivot", keys=[key(0, 20, foot)]),
                dict(
                    name="attach:saddle",
                    keys=sockets,
                    data="saddle" if name == "knight" else "",
                ),
            ],
        )
        sheet.save(root / "sprites" / meta["image"])
        write(root / "sprites" / (name + ".json"), dict(frames=frames, meta=meta))


def chapel(root, facade):
    """Complete the cropped gatehouse roof and give each face its own depth plane."""
    roof = Canvas((73, 92), 1, "slate")
    roof.image.paste(facade, (0, 26))
    for sign in (-1, 1):
        for i in range(36):
            x = 35 + i * sign
            base = 43 - i // 2
            top = 6 + i // 2
            roof.line("#201c30", (x, top), (x, base))
            for y in range(top + 2, base - 1):
                row = (base - y) // 4
                shade = (base - y) % 4 == 2 and (i + 2 * row) % 6 != 0
                ramp = ("#544c62", "#81748a") if sign < 0 else ("#2e2a41", "#4d495f")
                roof.pen.point((x, y), ramp[int(shade)])
            roof.pen.point((x, base - 1), "#b48a68" if sign < 0 else "#806159")
        roof.line("#b59880", (35, 6), (35 + sign * 35, 24))
    roof.line("#f9b960", (35, 2), (35, 40))
    roof.line("#ffe097", (32, 5), (38, 5))
    roof.poly("#251e33", (26, 40), (35, 20), (44, 40), (35, 46))
    roof.poly("#806776", (28, 39), (35, 24), (35, 44))
    roof.line("#f8c786", (26, 40), (35, 21), (44, 40))
    roof.oval("#fba142", 35, 36, 3, 4)
    roof.line("#fff2bd", (35, 33), (35, 39))
    for name, kind, lo, hi in (
        ("Chapel", "SouthFace", 0, 35),
        ("Vestry", "EastFace", 35, 73),
    ):
        file = name.lower() + ".png"
        roof.image.crop((lo, 0, hi, 92)).save(root / "sprites" / file)
        sprite = dict(
            image="../sprites/" + file, kind=kind, pivot=[35 - lo, 79], reveal=True
        )
        write(root / "prefabs" / (name + ".json"), dict(components=dict(Sprite=sprite)))
    write(
        root / "prefabs/Foundation.json",
        dict(
            components=dict(
                Occluder=dict(shape="Box", halfExtents=[18, 18], top=40),
                BlobShadow=dict(radius=28, strength=0.85),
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
    chapel(root, art["chapel"])
    rider_sheet(root)
    for name in ("Rider", "Tree", "Heather", "Lantern", "Stone", "DoorGlow"):
        item = read(GAME / "prefabs" / (name + ".json"))
        c = item["components"]
        if "Sprite" in c and name != "Rider":
            art[name.lower()].save(root / "sprites" / (name.lower() + ".png"))
        if name == "Rider":
            c["Sprite"] = {}
            c["PlayerControl"].update(turnAnimator=True, strideClip="run")
            c["PersonalMount"] = dict(id="millrace", foot="../sprites/sedge.json")
            pack = GAME.parents[1] / "art/actors/sedge/export"
            for stem in ("mare", "mounted", "sedge"):
                for ext in ("png", "json"):
                    source = pack / f"{stem}.{ext}"
                    shutil.copyfile(source, root / "sprites" / source.name)
            c["Animator"] = dict(
                sheet="../sprites/mare.json", clip="ride", direction="E"
            )
            c["Saddle"] = dict(rider="../sprites/mounted.json", action="interact")
            c["RevealFocus"] = dict(radius=31, height=16, strength=0.93)
        if name == "Tree":
            c["Occluder"] = dict(radius=4, top=36)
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
        if kind in ("Chapel", "Vestry"):
            o.setdefault("properties", []).append(prop("revealCorner", "bool", True))
        objects.append(o)

    place("Spawn", 120, 168)
    place("Chapel", 218, 134)
    place("DoorGlow", 200, 139, 33)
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
    place("Vestry", 218, 134)
    place("Foundation", 200, 116)
    entities["objects"] = objects
    walls = []
    for o in objects:
        if o["type"] not in ("Chapel", "Tree"):
            continue
        tree = o["type"] == "Tree"
        size = 8 if tree else 36
        offset = 4 if tree else 36
        walls.append(
            dict(
                id=len(objects) + len(walls) + 1,
                type="Wall",
                name=o["name"] + " base",
                x=o["x"] - offset,
                y=o["y"] - offset,
                width=size,
                height=size,
                properties=[
                    prop("zBottom", "int", 16),
                    prop("zTop", "int", 52 if tree else 56),
                ],
            )
        )
        if tree:
            walls[-1]["ellipse"] = True
    m["layers"].append(
        {
            "id": 3,
            "name": "Collision",
            "class": "Collision",
            "type": "objectgroup",
            "x": 0,
            "y": 0,
            "objects": walls,
        }
    )
    m["nextlayerid"] = 4
    m["nextobjectid"] = len(objects) + len(walls) + 1
    write(root / "maps/river.tmj", m)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    export(parser.parse_args().directory)
