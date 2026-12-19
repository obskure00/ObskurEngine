"""Build the M20.3 segment kit. Leaves authored maps alone."""

import json
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).parent


def write(name, obj):
    (ROOT / name).write_text(json.dumps(obj, indent=2) + "\n", encoding="utf-8")


def art(kind, length, rise):
    # Draw in coordinates along the wall and above its foot, then project each column.
    face = Image.new("RGBA", (length, 64))
    pen = ImageDraw.Draw(face)
    if kind in ("wall", "corner", "arch"):
        for x in range(length):
            bottom = 0 if kind != "arch" else 29 + (24 - abs(x - 24)) * 2 // 3
            for z in range(bottom, 48):
                dx = (x + z // 6 * 4) % 8
                color = ["#635c69", "#726977", "#857885", "#756977"][
                    (x // 8 + z // 6) % 4
                ]
                if dx == 0 or z % 6 == 0:
                    color = "#423d52"
                elif z % 6 == 5:
                    color = "#9e8c8a"
                if z < 3:
                    color = "#383648"
                if z >= 46 or (kind == "arch" and z < bottom + 3):
                    color = "#dfb685"
                if kind == "corner" and x in (0, 1, 14, 15):
                    color = "#b5947e"
                face.putpixel((x, 63 - z), tuple(bytes.fromhex(color[1:])) + (255,))
    elif kind == "roof":
        for y in range(4, 18):
            for x in range(length):
                c = ["#2f2a46", "#464268", "#645b82", "#514d74"][(x // 4 + y // 4) % 4]
                pen.point((x, y), "#9681a1" if y % 4 == 3 else c)
        pen.line((0, 18, length, 18), "#322433")
    elif kind == "window":
        pen.polygon([(2, 44), (2, 27), (8, 20), (13, 27), (13, 44)], "#382f41")
        pen.polygon([(4, 42), (4, 28), (8, 23), (11, 28), (11, 42)], "#f69c47")
        pen.rectangle((6, 30, 9, 40), "#ffdd83")
        pen.line((8, 23, 8, 42), "#603c47")
        pen.line((4, 33, 11, 33), "#603c47")
        pen.rectangle((1, 44, 14, 46), "#ceab89")
    elif kind == "ivy":
        for x in range(1, 16, 3):
            for y in range(18, 27 + x * 7 % 28):
                u = x + (y // 3) % 2
                pen.point((u, y), "#263b32")
                if y % 3 == 1:
                    pen.rectangle(
                        (u - 1, y, u + 1, y + 1), "#71914e" if y % 2 else "#49643b"
                    )
    image = Image.new("RGBA", (length, 64 + length // 2))
    for x in range(length):
        offset = (length - 1 - x if rise else x) // 2
        image.paste(face.crop((x, 0, x + 1, 64)), (x, offset))
    return image


kit = {}
for kind in ("wall", "corner", "arch", "roof", "window", "ivy"):
    span = 3 if kind == "arch" else 1
    length = span * 16
    kit[kind] = dict(role=kind, span=span)
    for axis in ("x", "y"):
        name = kind.capitalize() + axis.upper()
        kit[kind][axis] = name
        rise = axis == "y"
        art(kind, length, rise).save(ROOT / "sprites" / f"{name}.png")
        sprite = dict(
            image=f"../sprites/{name}.png",
            kind="Segment",
            pivot=[0, 64 + length // 2 if rise else 64],
        )
        if kind in ("roof", "window", "ivy"):
            sprite["depthBias"] = {"window": 0.25, "ivy": 0.5, "roof": 0.75}[kind]
        seg = dict(
            b=[0, -length] if rise else [length, 0],
            height=48,
            solid=kind in ("wall", "corner"),
        )
        write(
            f"prefabs/{name}.json",
            dict(components=dict(Sprite=sprite, SegmentProp=seg)),
        )
write("chapel.json", kit)
