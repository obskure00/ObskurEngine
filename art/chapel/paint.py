"""Painterly sheets, drawn in four art pixels per world unit."""

from random import Random
from PIL import Image, ImageDraw, ImageColor
import classic
from draw import Canvas, DUSK, render
from painterly import read, save


def roof(facade):
    c = Canvas((73, 92), 4, "shingles")
    for side in (-1, 1):
        slate = (
            ["#211e3d", "#37345c", "#5a5881", "#837895"]
            if side < 0
            else ["#12132b", "#252645", "#3b4161", "#666183"]
        )
        for row in range(11):
            for i in range(10):
                x = 35 + side * i * 3.8
                y = 5 + i * 1.9 + row * 3
                c.poly(
                    slate[0],
                    (x, y),
                    (x + side * 4, y + 2),
                    (x + side * 4, y + 5),
                    (x, y + 3),
                )
                c.poly(
                    c.rng.choice(slate[1:3]),
                    (x, y),
                    (x + side * 3.5, y + 1.75),
                    (x + side * 3.5, y + 4.5),
                    (x, y + 2.75),
                )
                c.line(slate[3], (x, y + 2.75), (x + side * 3.5, y + 4.5), width=0.28)
        c.line("#a48b86", (35, 5), (35 + side * 36, 23), width=0.75)
    c.image.alpha_composite(facade, (0, 104))
    c.line("#de9c67", (35, 2), (35, 29))
    c.line("#ffe3a1", (32, 5), (38, 5), width=0.6)
    for x in (3, 8, 28, 43, 50, 65):
        y = 24 + min(x, 72 - x) * 0.23
        c.line("#142438", (x, y - 3), (x + 2, y + 4), (x - 1, y + 14), width=0.6)
        for k in range(14):
            c.flecks(
                ["#1e3040", "#2e4d53", "#527262", "#94a363"],
                x + 1 - k / 7,
                y + k,
                3,
                3,
                14 - k,
            )
    return c.image


def masonry(side):
    panel = Image.new("RGBA", (128, 256))
    pen = ImageDraw.Draw(panel)
    glow = Image.new("RGBA", panel.size)
    light = ImageDraw.Draw(glow)
    rng = Random(132 + side)
    for x in range(128):
        foot = 191 + (x if side else 127 - x) // 2
        offset = abs(2 * x - 127) / 4
        for h in range(192):
            row = h // 16
            seam = (x + row % 2 * 19) % 41
            shade = ((x + row % 2 * 19) // 41 * 23 + row * 43) % 17 + rng.randrange(9)
            if h % 16 == 0 or seam == 0:
                shade = -10
            elif h % 16 == 1 or seam == 1:
                shade = 34
            if h // 4 in (3, 4, 42, 43) or x < 9:
                shade = 17 + h % 4 * 4
            color = (
                (29 + shade, 31 + shade, 55 + shade)
                if not side
                else (46 + shade, 42 + shade, 68 + shade)
            )
            if 44 <= h <= 154 - offset * 2 and offset < 18:
                color = "#181729"
                if 50 <= h <= 147 - offset * 2 and 1 < offset < 14:
                    if (x + h) % 22 < 3 or (x - h) % 22 < 3:
                        color = "#6d4350"
                    else:
                        color = ("#ffaf69", "#da6970", "#f29852", "#e58d72")[
                            (x // 20 + h // 19) % 4
                        ]
                        light.point((x, foot - h), "#ad5035" if h > 70 else "#ffda86")
            if h in (20, 176) or x == 10:
                color = "#b29c87"
            pen.point((x, foot - h), color)
    return panel, glow


def canopy(art):
    # A shaded silhouette underneath the bright flowers, with individual leaves above.
    c = Canvas((69, 59), 4, "flowering bough")
    for x, y in [(12, 17), (25, 14), (41, 9), (56, 17)]:
        c.flecks(["#54374c", "#653c5a", "#9e5d78"], x, y, 12, 9, 140)
    c.image.alpha_composite(art["tree"])
    for x, y in [(8, 14), (23, 10), (35, 7), (51, 13), (60, 17), (14, 22), (42, 22)]:
        for _ in range(100):
            p = x + c.rng.uniform(-7, 7)
            q = y + c.rng.uniform(-4, 5)
            c.oval(
                c.rng.choice(["#e39894", "#ffe6af", "#ffccc1", "#fff7e3"]),
                p,
                q,
                0.4,
                0.25,
            )
    return c.image


def joins(base, tops):
    image = Image.new("RGBA", (2048, 256))
    rng = Random(273)
    data = read(base / "maps/bank.tsj")
    for tile in data["tiles"]:
        n = tile["id"]
        style = tile["properties"][0]["value"]
        if n >= 4:
            edge, corner = map(int, style.split("/")[-2:])
        for y in range(64):
            half = min(y + 1, 64 - y) * 2 - 1
            for x in range(64 - half, 64 + half):
                if n < 4:
                    color = rng.choice(["#24304c", "#253450", "#283653", "#233c54"])
                    if (y + n * 9 + (x // 17)) % 19 == 0:
                        color = "#497587"
                else:
                    u, v = y + 0.5 + (x - 63.5) / 2, y + 0.5 - (x - 63.5) / 2
                    d = (v, 64 - u, 64 - v, u)
                    path = any(
                        (edge & (1 << i) and d[i] < rng.uniform(5, 15))
                        or (
                            corner & (1 << i)
                            and d[i] + d[(i + 1) % 4] < rng.uniform(12, 23)
                        )
                        for i in range(4)
                    )
                    color = tops.getpixel((x + 512 * int(path), y))
                if n < 4:
                    color = ImageColor.getrgb(color)
                image.putpixel((128 * (n % 16) + x, 64 * (n // 16) + y), color)
    return image


def hud(base, root):
    theme_folder = base.parents[1] / "assets/ui"
    theme = read(theme_folder / "theme.json")
    atlas = Image.new("RGBA", (64, 40))
    with Image.open(theme_folder / "theme.png") as icons:
        atlas.paste(icons)
    frame = Canvas((21, 21), 1, "gilt knotwork")
    for i, color in enumerate(("#140f24", "#876049", "#31263c", "#dab580", "#161326")):
        frame.pen.rectangle((i, i, 20 - i, 20 - i), fill=color)
    for x in (0, 20):
        for y in (0, 20):
            a = 1 if x == 0 else -1
            b = 1 if y == 0 else -1
            frame.line("#ffe2a4", (x + 7 * a, y + b), (x + a, y + 7 * b))
            frame.line("#a26e5d", (x + 6 * a, y + b), (x + a, y + 6 * b))
            frame.pen.point((x + 3 * a, y + 3 * b), "#6bc7d0")
            frame.pen.point((x + 2 * a, y + 2 * b), "#f7c47b")
    atlas.paste(frame.image, (0, 17))
    theme["slices"]["knot"] = dict(src=[0, 17, 21, 21], border=[9] * 4)
    atlas.save(root / "ui/theme.png")
    save(root / "ui/theme.json", theme)
    layout = dict(version=1, palette=0, components=[], nodes=[])
    for name, w, h in [
        ("Vitality", 94, 21),
        ("Oath", 139, 25),
        ("Notice", 184, 24),
        ("Action", 59, 25),
    ]:
        layout["components"].append(
            dict(
                name=name,
                size=[w, h],
                min=[8, 8],
                max=[512, 512],
                flow=0,
                padding=6,
                gap=2,
                frame="knot",
                colour="text",
            )
        )
    for name, component, anchor, x, y in [
        ("hp", 0, 0, 6, 6),
        ("target", 1, 1, 0, 34),
        ("quest", 2, 2, -6, 6),
        ("slot1", 3, 8, -128, -6),
        ("slot2", 3, 8, -67, -6),
        ("slot3", 3, 8, -6, -6),
    ]:
        layout["nodes"].append(
            dict(
                name=name,
                component=component,
                parent=-1,
                anchor=anchor,
                offset=[x, y],
                label="",
            )
        )
    save(root / "hud.json", layout)


def surfaces():
    # Paint the same broken courses as Classic with fine grain and chipped corners.
    rng = Random(86)
    image = Image.new("RGBA", (1024, 64))
    for i, joints in enumerate(classic.COURSES):
        rows = (0, 5 + i % 2, 10 + i // 2, 16)
        for y in range(64):
            half = min(y + 1, 64 - y) * 2 - 1
            for x in range(64 - half, 64 + half):
                u, v = (y + 0.5 + (x - 63.5) / 2) / 4, (y + 0.5 - (x - 63.5) / 2) / 4
                r = sum(v >= end for end in rows[1:3])
                j = sum(u >= end for end in joints[r][1:-1])
                dx = min(u - joints[r][j], joints[r][j + 1] - u)
                dy = min(v - rows[r], rows[r + 1] - v)
                q = rng.randrange(-5, 6)
                edge = min(dx, dy) + rng.uniform(-0.12, 0.12)
                value = (i * 13 + r * 7 + j * 11) % 25 + q
                if dx + dy < 0.9 or edge < 0.2:
                    value = -26 + q
                elif edge < 0.55:
                    value = (
                        32 + q if v - rows[r] < 1 or u - joints[r][j] < 1 else -5 + q
                    )
                image.putpixel(
                    (512 + 128 * i + x, y), (73 + value, 66 + value, 90 + value)
                )
                image.putpixel((128 * i + x, y), (29 + q, 56 + q, 62 + q))
        for _ in range(108):
            x, y = rng.randrange(128), rng.randrange(64)
            if abs(x - 64) + 2 * abs(y - 32) > 57:
                continue
            for blade in range(rng.randrange(2, 5)):
                a = x + 128 * i + blade - 1
                b = y + rng.randrange(-1, 2)
                k = rng.randrange(4)
                for step in range(1 + rng.randrange(5)):
                    at = (a + step // 2, b - step)
                    if 0 <= at[1] < 64 and image.getpixel(at)[3]:
                        image.putpixel(
                            at,
                            ((17, 36, 46), (28, 64, 66), (49, 86, 76), (77, 106, 83))[
                                k
                            ],
                        )
    return image


def shore():
    # Distant cypresses and blue haze behind the finite island.
    c = Canvas((160, 140), 4, "far shore")
    for row in range(560):
        k = abs(280 - row) // 12
        c.pen.line((0, row, 639, row), (34 + k, 38 + k, 67 + k))
    for layer in range(3):
        for i in range(42):
            x = c.rng.random() * 160
            y = 58 + layer * 17 + c.rng.uniform(-6, 6)
            height = c.rng.uniform(20, 50)
            color = ("#303557", "#242b4c", "#1b2540")[layer]
            for dx in (-160, 0, 160):
                a = x + dx
                c.poly(color, (a - 6, y), (a, y - height), (a + 6, y))
                for j in range(9):
                    b = y - j * height / 11
                    c.line(
                        color, (a - 7 + j * 0.7, b), (a, b - 6), (a + 7 - j * 0.7, b)
                    )
    return c.image


def draw(base, root):
    art = render(4, DUSK)
    art["tops"] = surfaces()
    shore().save(root / "sprites/shore.png")
    for name in ("tops", "heights", "cliffs"):
        art[name].save(root / "maps" / (name + ".png"))
    joins(base, art["tops"]).save(root / "maps/bank.png")
    building = roof(art["chapel"])
    art["chapel"] = building.crop((0, 0, 140, 368))
    art["vestry"] = building.crop((140, 0, 292, 368))
    art["tree"] = canopy(art)
    art["ash"] = render(4, dict(DUSK, bloom="10162e 18253b 234154 385b5c 739268"))[
        "tree"
    ]
    for name, side in [("arcade", True), ("aisle", False)]:
        art[name], art[name + "@emissive"] = masonry(side)
        art[name + "@emissive"].save(root / "sprites" / (name + "@emissive.png"))
    # Keep hand-keyed actors and ground inlays on their original pixel grid.
    for path in (base / "sprites").glob("*.png"):
        image = art.get(path.stem)
        if image is None:
            with Image.open(path) as source:
                image = source.resize(
                    (source.width * 4, source.height * 4), Image.Resampling.NEAREST
                )
        image.save(root / "sprites" / path.name)
    hud(base, root)
