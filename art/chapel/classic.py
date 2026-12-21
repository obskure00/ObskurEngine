"""Draw the Classic chapel sheets. Write only to a new review directory."""

import argparse
from pathlib import Path
from random import Random
import sys
import tempfile

from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "courtyard"))
from draw import CLASSIC, Canvas, render
from river import chapel, palette

GAME = HERE.parents[1] / "games/chapel"
DUSK = dict(CLASSIC, grass="1c2030 273238 414b3b 68704b b39c64",
            stone="201f33 383144 605363 906e70 c7a082",
            bloom="532e46 99414b cd6a4a e99e53 fbbf6a")

# Each tuft is a connected shadow, blade and two lit tips.
TUFTS = (
    ("..2..3", "103.2.", ".1121.", "..00.."),
    (".2....", ".31.2.", "0.2123", ".010.."),
    ("....2.", ".3.2..", "..1213", "00010."),
)
PATCHES = (
    ((10, 5, 0), (15, 6, 2), (17, 10, 1)),
    ((5, 7, 2), (11, 9, 0), (21, 6, 1)),
    ((11, 3, 0), (14, 5, 1), (16, 8, 2), (9, 8, 2)),
    ((14, 3, 1), (21, 7, 2)),
)
# Unequal courses and offset joints keep the path from reading as a grid.
COURSES = (
    ((0, 7, 16), (0, 5, 11, 16), (0, 9, 16)),
    ((0, 5, 10, 16), (0, 8, 16), (0, 4, 10, 16)),
    ((0, 10, 16), (0, 6, 16), (0, 8, 12, 16)),
    ((0, 5, 16), (0, 9, 16), (0, 6, 16)),
)


def ground():
    tops = Image.new("RGBA", (256, 16))
    pen = ImageDraw.Draw(tops)
    for i in range(4):
        x0 = 32 * i
        rng = Random(272 + i)
        joints = COURSES[i]
        rows = (0, 5 + i % 2, 10 + i // 2, 16)
        for y in range(16):
            half = 2 * min(y + 1, 16 - y) - 1
            for x in range(16 - half, 16 + half):
                pen.point((x0 + x, y), "#404937")
                u, v = y + .5 + (x - 15.5) / 2, y + .5 - (x - 15.5) / 2
                r = sum(v >= end for end in rows[1:3])
                j = sum(u >= end for end in joints[r][1:-1])
                d = min(v - rows[r], u - joints[r][j])
                end = min(rows[r + 1] - v, joints[r][j + 1] - u)
                shade = ("#736169", "#806b69", "#6b5960", "#84696b")[(i + r + j * 3) % 4]
                if d < .6 or (d < 1.1 and end < 1.4):
                    shade = "#443c49"
                elif d < 1.5 and rng.randrange(4):
                    shade = "#a18477"
                elif end < .9:
                    shade = "#5b4951"
                pen.point((128 + x0 + x, y), shade)
        for x, y, tuft in PATCHES[i]:
            for dy, row in enumerate(TUFTS[tuft]):
                for dx, key in enumerate(row):
                    at = (x0 + x + dx, y + dy)
                    if key != "." and tops.getpixel(at)[3]:
                        pen.point(at, ("#2c3835", "#515d39", "#798048", "#ac9b56")[int(key)])
    return tops


def vault(side):
    """A 32 unit arcade bay, seen from inside one of two perpendicular walls."""
    panel = Image.new("RGBA", (32, 64))
    pen = ImageDraw.Draw(panel)
    colors = (("#1a1a30", "#383448", "#4c4254", "#655566", "#a78571") if side
              else ("#18192a", "#28283d", "#37364d", "#50485f", "#8f7071"))
    for x in range(32):
        offset = abs(2 * x - 31)
        foot = 47 + (x if side else 31 - x) // 2
        for h in range(48):
            row = h // 6
            k = (x + 7 * (row % 2)) % 13
            shade = 0 if h % 6 == 0 or k == 0 else 1 + ((row * 5 + (x + row % 2 * 7) // 13) % 3)
            if h in (3, 4, 42, 43) or x < 3:
                shade = 3 if h % 2 else 2
            color = colors[shade]
            if 11 <= h <= 38 - offset // 2 and offset < 17:
                color = colors[0]
                if 13 <= h <= 36 - offset // 2 and 1 < offset < 13:
                    color = "#e88d52" if (x + h) % 6 and (x - h) % 6 else "#884856"
                    if h < 17:
                        color = "#ffc377"
            if h in (5, 44) or x == 3:
                color = colors[4]
            pen.point((x, foot - h), color)
    return panel


def figures():
    blue = Canvas((18, 25), 1, "scribe")
    blue.poly("#18172b", (1, 23), (4, 10), (1, 7), (6, 0), (12, 1), (16, 9),
              (13, 11), (16, 22), (10, 24))
    blue.poly("#46628b", (2, 22), (6, 11), (10, 8), (14, 21), (9, 23))
    blue.poly("#8398b8", (2, 8), (6, 1), (11, 2), (13, 6), (9, 5), (5, 10))
    blue.line("#ffe0a7", (5, 6), (9, 4), (12, 5))
    blue.line("#c78668", (7, 8), (10, 8))
    blue.poly("#64333b", (2, 12), (8, 14), (15, 11), (14, 16), (9, 19), (3, 17))
    blue.line("#f5cd91", (2, 12), (8, 14), (15, 11))
    blue.line("#f4b36d", (9, 14), (9, 17))
    bell = Canvas((18, 23), 1, "bell")
    bell.line("#2a2136", (2, 21), (2, 3), (15, 3), (15, 21), width=4)
    bell.line("#ad775f", (1, 21), (1, 2), (14, 2), (14, 21))
    bell.line("#ffe397", (0, 1), (17, 1))
    bell.poly("#214365", (3, 16), (6, 7), (9, 5), (12, 8), (14, 16))
    bell.poly("#458fa0", (4, 14), (7, 7), (9, 6), (10, 12))
    bell.line("#b1fff1", (6, 12), (7, 8), (9, 7))
    bell.line("#7affee", (3, 15), (14, 15))
    bell.oval("#ffcd6b", 9, 18, 1, 1)
    nell = Canvas((25, 26), 1, "ribbon seller")
    nell.poly(
        "#17162a",
        (1, 23),
        (4, 10),
        (3, 6),
        (6, 2),
        (12, 1),
        (17, 7),
        (14, 12),
        (20, 24),
        (8, 25),
    )
    nell.poly("#337463", (2, 22), (6, 11), (12, 10), (17, 23), (9, 24))
    nell.poly("#ac653c", (4, 8), (7, 2), (11, 2), (16, 7), (12, 5), (8, 6))
    nell.line("#ffce80", (4, 6), (9, 1), (12, 3))
    nell.line("#d19670", (9, 8), (13, 8), (11, 10))
    nell.line("#cee491", (5, 12), (10, 14), (14, 11))
    nell.poly("#482333", (9, 15), (23, 14), (22, 22), (12, 22))
    nell.line("#ffaf62", (10, 15), (23, 14))
    for x, colour in [(13, "#eba65c"), (16, "#72dbba"), (19, "#ff5572")]:
        nell.line(colour, (x, 14), (x + 1, 19), (x, 22))
    return {"scribe": blue.image, "bell": bell.image, "merchant": nell.image}


def inlays():
    rug = Canvas((120, 26), 1, "procession")
    rug.poly("#342437", (0, 13), (25, 0), (95, 0), (119, 13), (94, 25), (25, 25))
    rug.poly("#783243", (3, 13), (26, 1), (94, 1), (116, 13), (94, 24), (26, 24))
    for x in (24, 42, 60, 78, 96):
        rug.line("#ac674a", (x - 9, 13), (x, 8), (x + 9, 13), (x, 18), (x - 9, 13))
        rug.line("#de925b", (x - 3, 13), (x, 11), (x + 3, 13), (x, 15), (x - 3, 13))
    for y in (3, 22):
        rug.line("#ce8959", (26, y), (94, y))
    seal = Canvas((88, 44), 1, "oath")
    for r, color in [(43, "#2d273d"), (41, "#797484"), (39, "#333343"),
                     (33, "#4b4963"), (32, "#302f46")]:
        seal.oval(color, 44, 22, r, r // 2)
    for sign in (-1, 1):
        for x in (6, 14, 22):
            seal.line("#877676", (44 + x * sign, 14), (44, 23), (44 + x * sign, 30))
        seal.line("#ae895f", (44 + sign * 28, 22), (44, 10), (44 - sign * 28, 22))
    return {"runner": rug.image, "oath": seal.image}


def export(root):
    root.mkdir()
    for folder in ("sprites", "prefabs", "maps"):
        (root / folder).mkdir()
    art = render(1, DUSK)
    art["tops"] = ground()
    # Use the courtyard tile join recipe. Omit the river terrain from this pass.
    palette(root, art)
    for file in ("heights.png", "heights.tsj", "tops.tsj", "cliffs.tsj"):
        (root / "maps" / file).unlink()
    chapel(root, art["chapel"])
    images = {k: art[k] for k in ("tree", "tree@emissive", "heather", "rider", "stone")}
    images["ash"] = render(1, dict(DUSK, bloom="191e31 28303e 394540 525d46 888852"))["tree"]
    images.update(inlays())
    images.update(figures(), arcade=vault(True), aisle=vault(False))
    for name, image in images.items():
        image.save(root / "sprites" / (name + ".png"))


def check():
    with tempfile.TemporaryDirectory() as temp:
        out = Path(temp) / "classic"
        export(out)
        for file in out.rglob("*"):
            if not file.is_file():
                continue
            committed = GAME / file.relative_to(out)
            if file.suffix == ".png":
                with Image.open(file) as a, Image.open(committed) as b:
                    same = a.size == b.size and a.convert("RGBA").tobytes() == b.convert("RGBA").tobytes()
            else:
                same = file.read_bytes() == committed.read_bytes()
            if not same:
                raise SystemExit(f"Stale export: {committed}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument("--out", type=Path)
    target.add_argument("--check", action="store_true")
    args = parser.parse_args()
    if args.check:
        check()
    else:
        export(args.out)
