"""Cinder Orchard source art. Draw at the requested density, without resampling."""

import argparse
import json
import shutil
from tempfile import TemporaryDirectory
from pathlib import Path
from random import Random

from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parent
GAME = HERE.parents[1] / "games/courtyard"

# Shadow, dark, mid, light, edge. Each medium has its own palette.
CLASSIC = {
    "stone": "211f31 393445 625665 998082 d2b29a",
    "grass": "202730 313934 4e583c 85804a d0ae62",
    "wood": "201b2b 472635 814138 bd7051 f4b363",
    "bloom": "833b56 ce5f45 f8983f ffd66b fff8ca",
    "cloth": "29192f 5a183b 982549 e84d4c f69b6f",
}
DUSK = {
    "stone": "101329 222749 464c74 827996 c7adc0",
    "grass": "0c1830 142e42 285052 51816c b1b480",
    "wood": "14142b 332138 64374c a85f58 edac78",
    "bloom": "884765 eb8170 ffba7a ffe8ab fffff0",
    "cloth": "18142d 35255b 643784 ab63ae f09394",
}


class Canvas:
    def __init__(self, size, scale, name):
        self.s = scale
        self.image = Image.new("RGBA", tuple(n * scale for n in size))
        self.pen = ImageDraw.Draw(self.image)
        self.rng = Random(name)

    def xy(self, points):
        return [(round(x * self.s), round(y * self.s)) for x, y in points]

    def line(self, c, *points, width=1):
        self.pen.line(self.xy(points), c, width=max(1, round(width * self.s)))

    def poly(self, c, *points):
        self.pen.polygon(self.xy(points), c)

    def oval(self, c, x, y, a, b):
        self.pen.ellipse(self.xy([(x - a, y - b), (x + a, y + b)]), c)

    def flecks(self, colors, x, y, a, b, count):
        for _ in range(count * self.s):
            u, v = self.rng.uniform(-1, 1), self.rng.uniform(-1, 1)
            if u * u + v * v < 1:
                p, q = x + a * u, y + b * v
                self.line(
                    self.rng.choice(colors), (p, q), (p + 1 / self.s, q), width=0.3
                )


def render(s, palette, saddle_step=None):
    stone, grass, wood, sun, silk = [
        ["#" + c for c in ramp.split()] for ramp in palette.values()
    ]
    result = {}

    def sheet(name, w, h):
        result[name] = c = Canvas((w, h), s, name)
        return c

    # The 2:1 masks are half-open along both right edges.
    for name, n in (("heights", 3), ("tops", 8)):
        c = sheet(name, 32 * n, 16)
        for i in range(n):
            x = i * 32
            path = i >= 4 if name == "tops" else i == 2
            ramp = stone if path else grass
            for y in range(16 * s):
                half = min(y + 1, 16 * s - y) * 2 - 1
                left = (x + 16) * s - half
                right = (x + 16) * s + half - 1
                c.pen.line((left, y, right, y), ramp[2])
                for u in range(left, right + 1):
                    if path:
                        a, b = u - x * s + 2 * y, 2 * y - u + x * s
                        if min(a % (32 * s), b % (16 * s)) < s:
                            c.pen.point((u, y), stone[1])
                        elif min(a % (32 * s), b % (16 * s)) < 2 * s:
                            c.pen.point((u, y), stone[3])
                    if c.rng.randrange(36 * s) == 0:
                        c.pen.point((u, y), c.rng.choice(ramp[1:4]))
            if not path:
                for _ in range(3):
                    u, v = x + c.rng.randrange(10, 23), c.rng.randrange(5, 12)
                    c.line(grass[1], (u - 1, v), (u + 2, v))
                    c.line(c.rng.choice(grass[2:]), (u, v), (u + 1, v - 2), width=0.55)
    c = sheet("cliffs", 128, 24)
    for x in range(128 * s):
        east = x >= 64 * s
        y = (x % (16 * s)) // 2
        if east:
            y = 8 * s - 1 - y
        for j in range(16 * s):
            seam = j % (5 * s) == 0 or (x + (j // (5 * s)) * 4 * s) % (8 * s) == 0
            c.pen.point((x, y + j), stone[0 if seam else (1 if east else 2)])

    c = sheet("fence", 64, 16)
    for y in (5, 10):
        c.line(wood[0], (0, y + 1), (64, y + 1), width=3)
        c.line(wood[2], (0, y), (64, y), width=1.6)
        c.line(wood[3], (0, y - 1), (64, y - 1), width=0.55)
    for x in (2, 21, 43, 61):
        c.poly(wood[0], (x - 2, 15), (x - 2, 2), (x, 0), (x + 2, 2), (x + 2, 15))
        c.line(wood[2], (x, 2), (x, 13), width=2)
        c.line(wood[4], (x - 1, 2), (x, 1), (x + 1, 2), width=0.6)
        for y in (5, 10):
            c.oval(stone[4], x, y, 0.35, 0.35)
        c.flecks(grass[2:], x, 14, 4, 2, 16)

    c = sheet("lantern", 13, 19)
    c.poly(
        stone[0],
        (1, 17),
        (4, 13),
        (4, 10),
        (2, 9),
        (2, 5),
        (6, 0),
        (10, 5),
        (10, 9),
        (8, 10),
        (8, 13),
        (11, 17),
    )
    c.line(stone[3], (3, 16), (5, 13), (5, 11), width=1.3)
    c.line(wood[4], (2, 5), (6, 1), (10, 5))
    c.poly(sun[2], (3, 6), (9, 6), (8, 9), (4, 9))
    c.oval(sun[4], 6, 7, 1, 1.4)
    c.line(stone[3], (3, 10), (9, 10))

    c = sheet("stone", 17, 17)
    c.poly(stone[0], (2, 15), (4, 3), (7, 0), (13, 3), (14, 14), (10, 16))
    c.poly(stone[2], (3, 14), (5, 3), (8, 1), (11, 3), (10, 13))
    c.line(stone[4], (4, 9), (5, 3), (8, 1), (11, 3), width=0.7)
    c.line(stone[1], (7, 5), (7, 10))
    c.line(stone[1], (5, 7), (9, 7))
    c.flecks(grass[1:], 8, 14, 8, 2, 30)

    c = sheet("heather", 25, 15)
    for _ in range(40):
        x = c.rng.randrange(2, 22)
        y = c.rng.randrange(4, 13)
        c.line(c.rng.choice(grass[:4]), (12, 13), (x, y), (x - 1, y - 2), width=1.4)
        if c.rng.randrange(3) == 0:
            c.oval(c.rng.choice(silk[3:] + sun[3:]), x - 1, y - 2, 0.6, 0.6)

    # The copper orchard. Dark twigs carry clustered bright blossom tips.
    c = sheet("tree", 69, 59)
    for x, y in [(15, 56), (20, 51), (47, 57), (54, 53)]:
        c.line(wood[0], (34, 45), (x, y), width=3)
        c.line(wood[3], (34, 45), (x, y - 1), width=0.85)
    c.poly(
        wood[0],
        (24, 54),
        (31, 43),
        (28, 32),
        (35, 18),
        (41, 19),
        (35, 31),
        (40, 46),
        (46, 54),
    )
    c.poly(wood[2], (27, 53), (33, 44), (30, 31), (36, 19), (34, 34), (37, 44))
    c.line(sun[2], (27, 53), (32, 43), (29, 33), (33, 23), width=0.8)
    branches = [
        [(32, 40), (25, 30), (11, 26), (6, 19)],
        [(29, 33), (23, 22), (25, 10)],
        [(34, 35), (48, 27), (51, 15)],
        [(45, 29), (59, 24), (64, 16)],
        [(34, 29), (38, 15), (32, 6)],
        [(37, 19), (45, 13), (45, 8)],
    ]
    for branch in branches:
        c.line(wood[1], *branch, width=3)
        c.line(sun[2], *((x - 1, y - 1) for x, y in branch), width=0.8)
    for x, y, r in [
        (10, 19, 9),
        (21, 14, 10),
        (33, 9, 10),
        (46, 12, 10),
        (56, 19, 10),
        (17, 24, 7),
        (40, 19, 6),
        (30, 16, 6),
        (52, 24, 6),
    ]:
        c.oval(sun[0], x, y, r - 2, r * 0.58)
        for _ in range(24 * s):
            dx, dy = c.rng.uniform(-1, 1), c.rng.uniform(-1, 1)
            if dx * dx + dy * dy > 1:
                continue
            a, b = x + r * dx, y + r * 0.72 * dy
            k = max(0, min(3, round(1.7 - dx - dy)))
            c.oval(sun[k], a, b, 1.8 / s**0.5, 1.3 / s**0.5)
            c.line(sun[k + 1], (a - 1, b - 1), (a, b - 1), width=0.55)
        c.flecks(sun[3:], x - 2, y - 3, r, 0.55 * r, 22)
    c.flecks(sun[1:], 34, 54, 25, 4, 65)
    c.flecks(sun[1:], 33, 36, 31, 10, 18)

    # The optional animated tree reuses the albedo and carries an emissive overlay.
    glow = sheet("tree@emissive", 69, 59)
    for branch in branches:
        glow.line("#fa8240", *branch, width=1.6)
        glow.line("#fff1b6", *branch, width=0.75)
    for x, y in [(15, 20), (29, 15), (49, 13), (53, 22)]:
        glow.flecks(["#ffb25f", "#fffdea"], x, y, 9, 6, 16)
    pane = sheet("tracery", 44, 24)
    for x in (4, 14, 24, 34):
        for y in (3, 12):
            pane.poly(
                "#ff8e52", (x, y + 6), (x + 3, y), (x + 10, y + 3), (x + 7, y + 9)
            )
            pane.line("#ffe89c", (x + 1, y + 6), (x + 4, y + 1), width=0.9)

    # Gatehouse, with a pointed arch and a gold inlay on the western face.
    c = sheet("chapel", 73, 66)
    c.poly(stone[0], (0, 38), (0, 1), (72, 1), (72, 36), (35, 55))
    for side in (-1, 1):
        for row in range(9):
            for i in range(4):
                u = 35 + side * 9 * i
                y = 53 - 4.5 * i - row * 6
                ramp = c.rng.choice([2, 2, 3]) if side < 0 else c.rng.choice([1, 1, 2])
                c.poly(
                    stone[ramp],
                    (u, y),
                    (u + side * 8, y - 4),
                    (u + side * 8, y - 9),
                    (u, y - 5),
                )
                c.line(stone[ramp + 1], (u, y - 5), (u + side * 8, y - 9), width=0.55)
                c.flecks(stone[1:3], u + side * 4, y - 4, 3, 2, 4)
    for x in (2, 32, 63):
        y = 52 - abs(x - 35) * 0.5
        c.poly(stone[0], (x - 2, y), (x - 2, 4), (x + 3, 2), (x + 4, y))
        c.line(stone[3], (x, 4), (x, y - 2), width=3)
        for j in range(7):
            c.line(stone[4], (x - 2, y - j * 7), (x + 1, y - j * 7 + 1), width=0.6)
    for x, y, w, h in [(17, 45, 10, 31), (49, 33, 6, 22), (58, 27, 3, 14)]:
        slope = 0.5 if x < 35 else -0.5
        for inset, shade in [(0, stone[0]), (1, stone[4]), (2, stone[1]), (3, sun[1])]:
            r = w - inset
            c.poly(
                shade,
                (x - r, y - r * slope),
                (x - r, y - h * 0.62 - r * slope),
                (x, y - h + inset),
                (x + r, y - h * 0.62 + r * slope),
                (x + r, y + r * slope),
            )
        for j in range(1, w - 2):
            c.line(
                sun[3 if j % 2 else 2],
                (x - j, y - j * slope - 1),
                (x - j, y - h * 0.58 - j * slope),
                width=0.6,
            )
        c.line(wood[0], (x, y - h + 4), (x, y - 1))
        c.line(
            wood[0],
            (x - w + 3, y - h * 0.5 - w * slope),
            (x + w - 3, y - h * 0.5 + w * slope),
        )
    for i in range(3):
        c.poly(
            stone[1],
            (5 - i * 3, 40 + i * 3),
            (27 - i * 3, 51 + i * 3),
            (24 - i * 3, 54 + i * 3),
            (2 - i * 3, 43 + i * 3),
        )
        c.line(stone[4], (2 - i * 3, 42 + i * 3), (24 - i * 3, 53 + i * 3))
    for x in range(3, 72):
        y = 16 - abs(x - 35) * 0.45
        c.line(stone[0], (x, 0), (x, y))
        c.line(stone[2], (x, 0), (x, y - 3 - x % 3))
        if c.rng.randrange(5) == 0:
            c.flecks(grass[:4], x, y + 2, 4, 10, 34)
    c.line(sun[3], (30, 32), (30, 38), width=2)
    c.oval(sun[4], 30, 32, 1, 2)

    # A small blue spire caps the ridge. Ivy trails over the cornice.
    c.poly(stone[0], (27, 15), (35, 0), (43, 15), (35, 21))
    c.poly(stone[2], (28, 14), (35, 2), (35, 19))
    c.line(stone[4], (27, 14), (35, 1), (43, 14), width=0.7)
    c.poly(sun[2], (32, 12), (35, 6), (38, 12), (35, 16))
    c.line(sun[4], (35, 8), (35, 13), width=0.7)
    for x in (4, 27, 42, 59, 67):
        y = 15 - abs(x - 35) * 0.45
        c.line(grass[0], (x, y), (x + 2, y + 10), (x, y + 14))
        c.flecks(grass[:4], x, y + 3, 4, 10, 75)
    # Slate roof and projecting eaves.
    for side in (-1, 1):
        for i in range(35):
            x = 35 + i * side
            y = 17 - i * 0.5
            if i < 8:
                continue
            c.line(stone[0], (x, 0), (x, y + 1))
            for j in range(0, int(y), 3):
                c.line(
                    stone[1 if side > 0 else 2], (x, y - j), (x, y - j - 2), width=1.2
                )
                if i % 5 != 0:
                    c.line(
                        stone[2 if side > 0 else 3],
                        (x, y - j),
                        (x + 0.5, y - j),
                        width=0.35,
                    )
        c.line(stone[3], (35 + side * 7, 15), (35 + side * 34, 1), width=0.8)
    if s > 1:
        for x, y in [(17, 45), (49, 33)]:
            for j in range(3):
                for k in (-1, 1):
                    c.line(
                        wood[0],
                        (x, y - 7 - j * 4),
                        (x + k * 4, y - 11 - j * 4),
                        width=0.35,
                    )
            c.line(sun[4], (x - 2, y - 4), (x - 2, y - 11), width=0.55)
        for i in range(20):
            x = 35 + i * 1.8
            c.line(stone[3], (x, 53 - i * 0.9), (x + 1, 49 - i * 0.9), width=0.35)

    # Mare facing screen right. Staggered hooves, reins and cloak leave negative space.
    c = sheet("rider", 42, 37)
    for i, (x, y, k) in enumerate([(13, 24, 0), (24, 23, 0), (10, 25, 1), (27, 23, 1)]):
        dx = 3 if i == 0 else -2
        end = 32 if i < 2 else 34
        if saddle_step:
            reach = saddle_step if i in (0, 3) else -saddle_step
            dx += 3 * reach
            if reach < 0:
                end -= 2
        c.line(wood[k], (x, y), (x + dx, 28), (x + dx + 1, end), width=2.6)
        c.line(stone[0], (x + dx, end), (x + dx + 2, end), width=1.5)
        c.line(wood[3], (x - 1, y), (x + dx - 1, 28), width=0.6)
    c.line(wood[0], (11, 19), (6, 20), (3, 27), (1, 28), width=3)
    c.oval(wood[0], 18, 21, 12, 6)
    c.oval(wood[2], 17, 20, 10, 4)
    c.oval(wood[3], 12, 19, 3, 1)
    c.poly(
        wood[0],
        (21, 21),
        (29, 10),
        (31, 13),
        (35, 10),
        (35, 15),
        (40, 20),
        (37, 23),
        (32, 20),
        (30, 25),
        (25, 26),
    )
    c.poly(wood[2], (24, 21), (31, 14), (34, 15), (38, 20), (32, 18), (28, 24))
    c.line(wood[4], (33, 15), (38, 20), width=0.7)
    c.line(sun[3], (23, 17), (30, 22), (36, 19), width=0.6)
    c.oval(stone[0], 33, 16, 0.5, 0.5)
    c.poly(silk[0], (10, 17), (23, 17), (22, 25), (12, 24))
    c.line(sun[2], (11, 20), (13, 23), (20, 24))
    if saddle_step is not None:
        c = sheet("knight", 42, 37)
    c.line(stone[0], (18, 16), (23, 20), (21, 26), width=4)
    c.line(stone[3], (20, 19), (22, 20), (20, 25))
    c.line(stone[0], (20, 26), (24, 26), width=2)
    c.poly(stone[0], (15, 16), (17, 7), (23, 7), (24, 17))
    c.line(stone[3], (21, 10), (24, 15), (29, 16), width=2.5)
    c.line(stone[4], (21, 10), (24, 14), (28, 15), width=0.65)
    c.poly(silk[1], (19, 8), (15, 18), (4, 18), (1, 14), (8, 14), (15, 8))
    c.poly(silk[3], (19, 8), (12, 15), (3, 16), (11, 12), (15, 8))
    c.line(silk[4], (6, 14), (15, 8), (19, 8), width=0.7)
    c.oval(stone[0], 20, 6, 4, 4)
    c.poly(stone[3], (16, 6), (17, 3), (21, 2), (24, 5), (19, 5), (20, 9))
    c.line(stone[4], (17, 4), (19, 2), (22, 3), width=0.7)
    c.line(sun[3], (20, 6), (24, 6), width=0.5)
    c.line(silk[3], (19, 2), (15, 0), (11, 2), width=1.6)
    if s > 1:
        c.line(silk[4], (4, 17), (10, 16), (15, 13), width=0.4)
        c.line(wood[3], (2, 27), (6, 19), (10, 18), width=0.5)
        c.line(sun[2], (17, 6), (18, 9), (21, 10), width=0.5)
        for x in range(12, 20, 2):
            c.oval(sun[2], x, 22, 0.35, 0.35)
        for x in range(28, 33):
            c.line(wood[0], (x, 14), (x - 4, 17), width=0.5)
        c.line(stone[4], (20, 20), (22, 21), (21, 23), width=0.5)
    # Bell warden. Copper antlers, cold flame and a wind-torn mantle.
    c = sheet("warden", 26, 30)
    ink, night, teal, mist, flame = (
        ("#171328", "#2e2342", "#2b696e", "#6ecba8", "#dbffda")
        if s == 1
        else ("#0b0922", "#221a46", "#246687", "#63dde2", "#eaffee")
    )
    c.oval(ink, 12, 27, 5, 1)
    for x, y in ((1, 21), (4, 17), (8, 24), (20, 23), (22, 16)):
        c.oval(mist, x, y, 0.5, 0.5)
    c.poly(
        ink,
        (13, 9),
        (20, 13),
        (22, 19),
        (17, 16),
        (20, 24),
        (13, 21),
        (11, 26),
        (9, 22),
        (3, 24),
        (7, 18),
        (2, 20),
        (7, 13),
    )
    c.poly(
        night,
        (11, 11),
        (16, 13),
        (18, 21),
        (13, 18),
        (11, 23),
        (10, 20),
        (5, 22),
        (9, 15),
        (6, 16),
    )
    c.poly(teal, (7, 13), (12, 11), (16, 13), (9, 15), (5, 18))
    c.line(mist, (6, 14), (10, 12), (13, 13))
    for sign in (-1, 1):
        x = 13 + sign * 5
        c.line(ink, (13, 10), (x, 6), (x + sign * 2, 1), width=2)
        c.line(sun[1], (13, 9), (x, 6), (x + sign * 2, 1))
        c.line(sun[3], (x, 5), (x, 3))
        c.line(sun[2], (x, 6), (x + sign * 4, 5), (x + sign * 5, 3))
    c.oval(ink, 13, 9, 5, 4)
    c.poly(teal, (9, 8), (13, 5), (17, 7), (13, 7))
    c.line(mist, (11, 6), (13, 5), (16, 6))
    c.oval(mist, 15, 10, 2, 1)
    c.line(flame, (14, 10), (16, 9))
    c.line(sun[2], (9, 13), (14, 16), (18, 13))
    c.oval(flame, 14, 16, 1, 1)
    c.line(ink, (23, 10), (20, 26), width=2)
    c.line(sun[2], (23, 10), (20, 26))
    c.oval(teal, 23, 9, 2, 2)
    c.line(flame, (23, 10), (24, 7))
    if s > 1:
        for i in range(3):
            c.line(teal, (11 + i * 2, 17), (8 + i * 4, 21), width=0.35)
        c.line(mist, (22, 8), (21, 6), (23, 4), width=0.5)
        c.line(sun[3], (13, 15), (14, 16), (16, 14), width=0.4)

    return {name: c.image for name, c in result.items()}


def study(s, sprites, front):
    """Offline colour and silhouette proof. The game supplies its own depth and lighting."""
    garden = json.loads((GAME / "maps/garden.tmj").read_text())
    ground, props = garden["layers"]
    w = garden["width"]
    stage = Canvas((240, 135), s, "orchard")
    for i, gid in enumerate(ground["data"]):
        x, y = i % w, i // w
        u = 120 + 16 * (x - y)
        v = 67 + 8 * (x + y - 20) + (16 if gid == 1 else 0)
        if gid > 1:
            for offset, dx, face in [(w, -16, 0), (1, 0, 4)]:
                if i + offset < len(ground["data"]) and ground["data"][i + offset] == 1:
                    a = face * 16 * s
                    wall = sprites["cliffs"].crop((a, 0, a + 16 * s, 24 * s))
                    stage.image.alpha_composite(wall, ((u + dx) * s, (v + 8) * s))
        col = (4 * (gid == 3) + stage.rng.randrange(4)) * 32 * s
        top = sprites["tops"].crop((col, 0, col + 32 * s, 16 * s))
        stage.image.alpha_composite(top, ((u - 16) * s, v * s))

    # The dusk proof adds lichen, ground cover, wildflowers and cool penumbra.
    for y in range(135 * s):
        for x in range(240 * s):
            r, g, b, _ = stage.image.getpixel((x, y))
            variation = stage.rng.uniform(-6, 6)
            value = 1 - 0.25 * ((x / (120 * s) - 1) ** 2 + (y / (68 * s) - 1) ** 2)
            stage.pen.point(
                (x, y), tuple(max(0, int(v * value + variation)) for v in (r, g, b))
            )
    for _ in range(4600):
        x, y = stage.rng.uniform(0, 240), stage.rng.uniform(0, 135)
        r, g, b, _ = stage.image.getpixel((int(x * s), int(y * s)))
        if g - r < 15 or g < 33:
            continue
        color = stage.rng.choice(["#112338", "#1b3741", "#314d50", "#41625b"])
        stage.line(color, (x - 1, y), (x + 1.2, y), width=0.5)
        stage.line(color, (x, y), (x + 0.6, y - 1.2), width=0.35)
    grass_mask = stage.image.copy()
    for x, y in [
        (16, 84),
        (50, 95),
        (207, 70),
        (170, 92),
        (114, 22),
        (86, 45),
        (8, 10),
        (142, 3),
        (197, 125),
        (157, 112),
    ]:
        for _ in range(85):
            a, b = x + stage.rng.gauss(0, 8), y + stage.rng.gauss(0, 3)
            if not (0 <= a < 240 and 0 <= b < 135):
                continue
            red, green, _, _ = grass_mask.getpixel((int(a * s), int(b * s)))
            if green - red < 15:
                continue
            stage.line("#152536", (a - 1, b), (a + 1, b), width=1)
            stage.line(
                stage.rng.choice(["#456364", "#568c74", "#274658"]),
                (a, b),
                (a - 1, b - 2),
                width=0.65,
            )
            if stage.rng.randrange(3) == 0:
                stage.oval(
                    stage.rng.choice(["#ffc194", "#ae698a", "#b4a7ce"]),
                    a - 1,
                    b - 2,
                    0.4,
                    0.4,
                )

    actors = []
    for obj in props["objects"]:
        kind = obj["type"]
        if kind == "DoorGlow":
            continue
        if kind == "Spawn":
            kind = "Rider"
        x, y = obj["x"], obj["y"]
        if front and kind == "Lantern":
            x += 8
            y += 8
        u, v = 120 + x - y, 67 + (x + y) // 2 - 160
        data = json.loads((GAME / "prefabs" / (kind + ".json")).read_text())[
            "components"
        ]
        a, b = data["Sprite"]["pivot"]
        shadow = data.get("BlobShadow", {}).get("radius", 0)
        if shadow:
            for j in range(7):
                shade = "#14162b" if j > 3 else "#1a273b"
                stage.oval(
                    shade,
                    u + 3 - j * 0.5,
                    v,
                    shadow * (1.25 - 0.08 * j),
                    shadow * (0.34 - 0.03 * j),
                )
        actors.append((v, u, kind, a, b))
    for v, u, kind, a, b in sorted(actors):
        stage.image.alpha_composite(sprites[kind.lower()], ((u - a) * s, (v - b) * s))
    for x, y in [
        (18, 45),
        (24, 62),
        (71, 60),
        (225, 14),
        (214, 42),
        (199, 53),
        (205, 63),
        (35, 31),
        (136, 93),
    ]:
        for k in range(10):
            stage.flecks(
                ["#20344a", "#334b4a", "#4b6965", "#748d68"],
                x,
                y + k * 0.8,
                6 - k * 0.4,
                2,
                15,
            )
    # Light pools are part of the paint study only.
    for x, y, r, col in [
        (51, 23, 53, (255, 147, 94)),
        (166, 46, 37, (255, 140, 44)),
        (90, 95 if front else 87, 12, (255, 159, 36)),
    ]:
        for j in range(-r * s, r * s):
            for i in range(-r * s, r * s):
                u, v = x * s + i, y * s + j
                if not (0 <= u < 240 * s and 0 <= v < 135 * s):
                    continue
                power = max(0, 1 - (i * i + j * j) / (r * s) ** 2) ** 3 * 0.32
                rgb = stage.image.getpixel((u, v))
                stage.pen.point(
                    (u, v),
                    tuple(min(255, round(a + b * power)) for a, b in zip(rgb, col)),
                )
    return stage.image


def exports():
    for name, image in render(1, CLASSIC).items():
        folder = "maps" if name in ("cliffs", "tops", "heights") else "sprites"
        yield GAME / folder / (name + ".png"), image
    dusk = render(4, DUSK)
    for front in (False, True):
        side = "front" if front else "behind"
        yield HERE / ("dusk_" + side + ".png"), study(4, dusk, front)


def dusk_project(destination):
    """Export a playable project with native 4x sheets and logical map coordinates."""
    scale = 4
    if destination.exists() or GAME in destination.resolve().parents:
        raise SystemExit("Choose a new directory outside the source game")
    shutil.copytree(GAME, destination)
    for name, image in render(scale, DUSK).items():
        folder = "maps" if name in ("cliffs", "tops", "heights") else "sprites"
        image.save(destination / folder / (name + ".png"))

    def write(path, data):
        path.write_text(json.dumps(data, indent=2) + "\n")

    for path in (destination / "maps").glob("*.tsj"):
        sheet = json.loads(path.read_text())
        for field in ("tilewidth", "tileheight", "imagewidth", "imageheight"):
            sheet[field] *= scale
        write(path, sheet)
    for path in (destination / "prefabs").glob("*.json"):
        prefab = json.loads(path.read_text())
        for component in ("Sprite", "LightSprite"):
            sprite = prefab["components"].get(component, {})
            if "pivot" in sprite:
                sprite["pivot"] = [p * scale for p in sprite["pivot"]]
                write(path, prefab)
    path = destination / "sprites/ember.json"
    data = json.loads(path.read_text())
    for rect in [data["frames"][0]["frame"], data["meta"]["size"]]:
        for axis in ("w", "h"):
            rect[axis] *= scale
    for item in data["meta"]["slices"]:
        bounds = item["keys"][0]["bounds"]
        for axis in ("x", "y"):
            bounds[axis] *= scale
    write(path, data)
    path = destination / "game.json"
    manifest = json.loads(path.read_text())
    manifest.update(artPixelsPerUnit=scale, resolution=[640, 360])
    write(path, manifest)


def check_pixels(path, image):
    with Image.open(path) as old:
        if (
            old.size != image.size
            or old.mode != image.mode
            or old.tobytes() != image.tobytes()
        ):
            raise SystemExit(f"Stale artwork: {path}")


def check_dusk():
    with TemporaryDirectory() as tmp:
        expected = Path(tmp) / "dusk"
        dusk_project(expected)
        for file in expected.rglob("*"):
            if not file.is_file():
                continue
            actual = GAME.with_name("courtyard-dusk") / file.relative_to(expected)
            if not actual.is_file():
                raise SystemExit(f"Missing dusk export: {actual}")
            if file.suffix == ".png":
                with Image.open(file) as image:
                    check_pixels(actual, image)
            elif json.loads(actual.read_text()) != json.loads(file.read_text()):
                raise SystemExit(f"Stale dusk data: {actual}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument(
        "--dusk-project",
        type=Path,
        help="Export the dense art to a new project directory",
    )
    modes.add_argument(
        "--check", action="store_true", help="Compare decoded pixels without writing"
    )
    args = parser.parse_args()
    if args.dusk_project:
        dusk_project(args.dusk_project)
        raise SystemExit(0)
    for path, image in exports():
        if args.check:
            check_pixels(path, image)
        else:
            image.save(path)
    if args.check:
        check_dusk()
