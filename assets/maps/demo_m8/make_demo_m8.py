#!/usr/bin/env python3
"""Builds the demo_m8 map (roadmap M8.8): the forest-and-river showcase with the dusk courtyard
of the reference look (ARCHITECTURE.md §1.2).

A river runs along the west edge. North of the courtyard a forest of swaying, revealing trees
stands in dense grass; south of it lies the courtyard: flagstones in front of the corner of a
ruined chapel with a wall torch, a glowing tree (added by the demo, it needs an emissive map),
fences on the 2:1 diagonals, pots and standing stones, and a raised stone ledge in the
foreground. Three zones (forest, courtyard, river) override the dusk environment and blend as
the hero walks between them.

Writes demo_m8.tmj, its tilesets (heights, water, cover brush and items), the prop art in art/,
the prefabs in prefabs/ and the warm grading LUT ../../luts/dusk_warm.png. Uses demo_m4's
terrain tileset in place. Run from the repository root:

    python3 assets/maps/demo_m8/make_demo_m8.py

The files are meant to be edited in Tiled from here on; rerunning the script overwrites them.
Positions the demo builds from (the glowing tree, the torch flame) are objects of the Showcase
layer, which the engine does not spawn.
"""
import json
import math
import random
from pathlib import Path

from PIL import Image

OUT = Path(__file__).resolve().parent
ART = OUT / "art"
PREFABS = OUT / "prefabs"
LUTS = OUT.parent.parent / "luts"
W, H = 32, 32
T = 16

rng = random.Random(8)


def prop(name, value, kind="string"):
    return {"name": name, "type": kind, "value": value}


def write_json(path, data):
    path.write_text(json.dumps(data, indent=1) + "\n")


def diamond(color, fill=None):
    """A 32 × 16 top diamond; fill(x, y, u, v) may pick each texel's colour."""
    img = Image.new("RGBA", (32, 16), (0, 0, 0, 0))
    for y in range(16):
        for x in range(32):
            dx, dy = x + 0.5 - 16.0, y + 0.5
            u, v = dy + dx / 2, dy - dx / 2
            if 0 <= u < 16 and 0 <= v < 16:
                img.putpixel((x, y), fill(x, y, u, v) if fill else color)
    return img


def strip(tiles):
    out = Image.new("RGBA", (sum(t.width for t in tiles), max(t.height for t in tiles)))
    x = 0
    for t in tiles:
        out.paste(t, (x, 0))
        x += t.width
    return out


def tileset(name, image, tw, th, count, tiles, offset=None):
    data = {"type": "tileset", "version": "1.10", "tiledversion": "1.12.0", "name": name,
            "image": image.name if isinstance(image, Path) else image,
            "tilewidth": tw, "tileheight": th, "tilecount": count, "columns": count,
            "margin": 0, "spacing": 0, "tiles": tiles}
    img = Image.open(OUT / data["image"])
    data["imagewidth"], data["imageheight"] = img.size
    data["columns"] = min(count, img.size[0] // tw)  # grids (ground.png) wrap
    if offset:
        data["tileoffset"] = {"x": offset[0], "y": offset[1]}
    return data


def mix(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(len(a)))


ART.mkdir(exist_ok=True)
PREFABS.mkdir(exist_ok=True)
LUTS.mkdir(exist_ok=True)

# --- Heights: level and terrain per tile; flat diamonds for the editor. ---------------------
HEIGHTS = [
    ("river bed", 0, 1), ("grass", 1, 0), ("dirt", 1, 1), ("flagstones", 1, 2),
    ("stone ledge", 2, 2), ("grass ledge", 2, 0),
]
RIVER, GRASS, DIRT, FLAG, LEDGE, GRASS2 = range(len(HEIGHTS))
strip([diamond((60 + 60 * lv, 60 + 40 * lv, 70 + 30 * tr, 255)) for _, lv, tr in HEIGHTS]).save(
    OUT / "heights.png")
write_json(OUT / "heights.tsj", tileset("heights", "heights.png", 32, 16, len(HEIGHTS), [
    {"id": i, "properties": [prop("name", n), prop("level", lv, "int"), prop("terrain", tr, "int")]}
    for i, (n, lv, tr) in enumerate(HEIGHTS)]))

# --- Water: a Ground top whose ripple colours are palette-cycle keys (cycle table 1). ------
# WATER picks the look (the prototypes of the M8 water review): A, the one repeated tile; B, a
# tile per cell from world-space noise, so nothing repeats; C, B with depth (lighter shallows
# along the banks) and bank foam; D, C with streaks along the current whose glints travel
# downstream.
import os  # noqa: E402

WATER = os.environ.get("WATER", "A")


def is_river(x, y):
    """The river runs north to south between a narrow far bank (x 0–1) and the forest."""
    return 2 <= x <= 4 or (x == 5 and y % 9 in (4, 5, 6))

WATER_KEYS = [(38, 70, 92, 255), (52, 92, 112, 255), (78, 124, 140, 255)]
WATER_DEEP = (26, 50, 70, 255)


def water_texel(x, y, u, v):
    # Diagonal ripple bands along the current; the keys rotate, so the bands drift.
    band = (int(u * 0.75 + v * 0.25) + (x // 7)) % 6
    if band < 3:
        return WATER_KEYS[band] if (x + y) % 3 else WATER_DEEP
    return WATER_DEEP


def lattice(ix, iy, seed):
    h = (ix * 374761393 + iy * 668265263 + seed * 2147483647) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0


def noise(x, y, seed=0):
    """Smooth value noise in 0–1."""
    ix, iy = math.floor(x), math.floor(y)
    fx, fy = x - ix, y - iy
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    a = lattice(ix, iy, seed) + (lattice(ix + 1, iy, seed) - lattice(ix, iy, seed)) * fx
    b = lattice(ix, iy + 1, seed) + (lattice(ix + 1, iy + 1, seed) - lattice(ix, iy + 1, seed)) * fx
    return a + (b - a) * fy


BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]
DEEP, MID, SHALLOW = (22, 46, 66, 255), (30, 62, 84, 255), (44, 84, 98, 255)
FOAM, FOAM_EDGE = (118, 146, 156, 255), (82, 114, 128, 255)
RING6 = [(36, 72, 94, 255), (44, 84, 106, 255), (62, 106, 126, 255), (90, 136, 150, 255),
         (63, 106, 126, 255), (44, 84, 107, 255)]
# E-G (pond look): posterized hard-edged depth bands, a dark band under the far bank, a light
# rim at the near one, short screen-horizontal ripple dashes and glints whose keys run through
# a ring that flashes to white; F adds expanding rain rings (tile animation), G is a darker teal
# for dusk with rings, lily pads and stones.
POND = {
    "E": dict(shadow=(18, 48, 74), deep=(26, 74, 110), mid=(40, 110, 150), light=(78, 160, 186),
              shallow=(120, 196, 206), ring=(190, 230, 236), white=(236, 250, 250)),
    "G": dict(shadow=(14, 36, 46), deep=(20, 58, 70), mid=(30, 86, 96), light=(56, 124, 128),
              shallow=(92, 158, 150), ring=(160, 210, 200), white=(226, 246, 236)),
}
POND["F"] = POND["E"]
# H: E's layout with the original (A) look mixed in: its colours halfway to A's muted blues and
# A's diagonal ripple bands drifting over the deeper water.
_A = dict(shadow=(20, 40, 56), deep=(26, 50, 70), mid=(38, 70, 92), light=(52, 92, 112),
          shallow=(78, 124, 140), ring=(118, 146, 156), white=(190, 210, 214))
POND["H"] = {k: tuple(int(round((POND["E"][k][i] + _A[k][i]) / 2)) for i in range(3))
             for k in _A}
PP = {k: tuple(v) + (255,) for k, v in POND.get(WATER, POND["E"]).items()}


def nudge(c, k):
    """A key colour one step off c, so it is unique in the atlas but looks the same."""
    return (min(255, c[0] + k), c[1], max(0, c[2] - k), 255)


POND_RING = [nudge(PP["mid"], 1), nudge(PP["light"], 1), nudge(PP["light"], 2),
             nudge(PP["ring"], 1), nudge(PP["white"], 1), nudge(PP["ring"], 2),
             nudge(PP["light"], 3), nudge(PP["mid"], 2)]
WATER_CYCLE = {"A": (WATER_KEYS, 0.3), "B": (WATER_KEYS, 0.3), "C": (RING6, 0.2),
               "D": (RING6, 0.12), "E": (POND_RING, 0.14), "F": (POND_RING, 0.14),
               "G": (POND_RING, 0.16), "H": (POND_RING, 0.14), "I": (WATER_KEYS, 0.3), "J": (WATER_KEYS, 0.3),
               "K": (WATER_KEYS, 0.3), "L": (WATER_KEYS, 0.25), "M": (WATER_KEYS, 0.2), "N": (WATER_KEYS, 0.3),
               "O": (WATER_KEYS, 0.55), "P": (WATER_KEYS, 0.55), "Q": (WATER_KEYS, 0.55), "R": (WATER_KEYS, 0.3), "S": (WATER_KEYS, 0.5), "T": (WATER_KEYS, 0.5)}[WATER]


def bank_distance(wx, wy):
    """World units from (wx, wy) to the nearest land, up to 48."""
    best = 48.0
    cx, cy = int(wx // T), int(wy // T)
    for ny in range(cy - 3, cy + 4):
        for nx in range(cx - 3, cx + 4):
            if 0 <= ny < H and 0 <= nx < W and not is_river(nx, ny):
                dx = max(nx * T - wx, 0.0, wx - (nx + 1) * T)
                dy = max(ny * T - wy, 0.0, wy - (ny + 1) * T)
                best = min(best, math.hypot(dx, dy))
    return best


def water_cell(cx, cy):
    """One river cell's tile, from world-space patterns, so neighbouring cells join up."""
    def texel(x, y, u, v):
        wx, wy = cx * T + u, cy * T + v
        b = BAYER[y % 4][x % 4] / 16.0
        if WATER == "B":
            base = MID if noise(wx / 14, wy / 22, 3) > 0.62 + 0.08 * b else DEEP
            n = noise(wx / 9, wy / 13, 1)
            if abs(n - 0.5) < 0.035:  # contour ripples
                return WATER_KEYS[int(wy / 5 + wx / 9) % 3]
            return base
        d = bank_distance(wx, wy)
        if d < 1.0:
            return FOAM if noise(wx / 3, wy / 3, 7) > 0.4 else FOAM_EDGE
        if d < 2.5 and noise(wx / 2, wy / 2, 8) > 0.55:
            return FOAM_EDGE
        depth = d / 20.0 + (noise(wx / 18, wy / 26, 3) - 0.5) * 0.5
        base = SHALLOW if depth < 0.35 + 0.2 * b else (MID if depth < 0.8 + 0.2 * b else DEEP)
        if WATER == "C":
            n = noise(wx / 9, wy / 13, 1)
            if abs(n - 0.5) < 0.035:
                return RING6[int(wy / 4 + wx / 7) % 6]
            return base
        # D: streaks along the current (y), their glints in phase along it, so they travel.
        n = noise(wx / 3.2, wy / 16, 5)
        if n > 0.74 - 0.04 * b:
            return RING6[int(wy / 3) % 6]
        return base
    return texel


def hash01(*k):
    return lattice(k[0], k[1], 97 + (k[2] if len(k) > 2 else 0))


RING_FRAMES = 12
PAD = [(40, 78, 40, 255), (62, 108, 52, 255), (96, 146, 72, 255)]
STONE = [(52, 56, 60, 255), (84, 88, 90, 255), (120, 122, 120, 255)]


def ring_cells():
    """River cells that carry a rain ring (F, G), with their phase."""
    if WATER not in ("F", "G"):
        return {}
    out = {}
    for x, y in [(x, y) for y in range(H) for x in range(W) if is_river(x, y)]:
        if hash01(x, y, 5) < 0.16:
            out[(x, y)] = int(hash01(x, y, 6) * RING_FRAMES)
    return out


def pond_extras():
    """Screen-space lily pads and stones (G): (px, py, kind)."""
    if WATER != "G":
        return []
    out = []
    for x, y in [(x, y) for y in range(H) for x in range(W) if is_river(x, y)]:
        h = hash01(x, y, 9)
        sx, sy = (x - y) * 16, (x + y) * 8 + 8
        jx, jy = int((hash01(x, y, 10) - 0.5) * 10), int((hash01(x, y, 11) - 0.5) * 4)
        if h < 0.22:
            out.append((sx + jx, sy + jy, "pad"))
        elif h > 0.95:
            out.append((sx + jx, sy + jy, "stone"))
    return out


RINGS = ring_cells()
EXTRAS = pond_extras()


def pond_cell(cx, cy, frame=None):
    """E-G: one river cell; frame (F, G) draws its rain ring at that step."""
    def texel(x, y, u, v):
        wx, wy = cx * T + u, cy * T + v
        px, py = (cx - cy) * 16 + x - 16, (cx + cy) * 8 + y
        for ex, ey, kind in EXTRAS:
            dx, dy = (px - ex) / (4.5 if kind == "pad" else 2.5), (py - ey) / (2.6 if kind == "pad" else 1.6)
            r2 = dx * dx + dy * dy
            if r2 <= 1.0:
                if kind == "pad":
                    if px > ex and abs(py - ey) < 0.6:
                        break  # the notch shows water
                    return PAD[0] if r2 > 0.6 and py >= ey else (PAD[2] if dy < -0.4 else PAD[1])
                return STONE[2] if dy < -0.3 else (STONE[1] if r2 < 0.6 else STONE[0])
            if kind == "pad" and 1.0 < r2 < 1.5 and py > ey:
                return PP["shadow"]  # the pad's shade on the water
        if frame is not None and (cx, cy) in RINGS:
            f = (frame + RINGS[(cx, cy)]) % RING_FRAMES
            rcx, rcy = (cx - cy) * 16, (cx + cy) * 8 + 8
            r = 0.6 + f * 0.55
            e = math.hypot((px - rcx) / 2.0, py - rcy)
            if abs(e - r) < 0.5 and f < RING_FRAMES - 1:
                return PP["white"] if f < 3 else (PP["ring"] if f < 7 else PP["light"])
        far = wx - 2 * T  # the far (west) bank casts its shade
        if far < 2.5 or (far < 4.5 and (px + py) % 2 == 0):
            return PP["shadow"]
        d = bank_distance(wx, wy)
        if d < 1.2:
            return PP["shallow"] if far > 6 else PP["shadow"]
        depth = d + (noise(wx / 10, wy / 14, 3) - 0.5) * 9
        base = (PP["shallow"] if depth < 3.5 else PP["light"] if depth < 7.5 else
                PP["mid"] if depth < 15 else PP["deep"])
        # Ripple dashes: short screen-horizontal strokes, each a cycle key.
        gx, gy = px // 9, py // 3
        if hash01(gx, gy, 1) < 0.34 and py % 3 == 1:
            s0 = int(hash01(gx, gy, 2) * 5)
            ln = 2 + int(hash01(gx, gy, 3) * 3)
            if s0 <= px % 9 < s0 + ln:
                return POND_RING[int(hash01(gx, gy, 4) * 8)]
        if WATER == "H" and depth >= 7.5 and (px + py) % 3:
            band = int((wx * 0.75 + wy * 0.25) / 1.5) % 8
            if band < 3:  # A's bands; consecutive keys, so they drift with the cycle
                return POND_RING[band]
        if hash01(px, py, 12) < 0.012 and far > 6:
            return POND_RING[int(hash01(px, py, 13) * 8)]
        return base
    return texel


# I: the original (A) with gentle depth: its ripple bands over a base a step lighter by the
# banks and a step darker mid-stream and under the far bank, the steps dithered together.
DEPTH_TONES = [(48, 86, 108, 255), (37, 68, 90, 255), (26, 50, 70, 255), (19, 38, 55, 255)]


def depth_cell(cx, cy):
    def texel(x, y, u, v):
        wx, wy = cx * T + u, cy * T + v
        px, py = (cx - cy) * 16 + x - 16, (cx + cy) * 8 + y
        band = (int(wx * 0.75 + wy * 0.25) + px // 7) % 6
        if band < 3 and (px + py) % 3:
            return WATER_KEYS[band]
        return depth_tone(wx, wy, px, py)
    return texel


def depth_tone(wx, wy, px, py):
    """I's base: a step lighter by the banks, darker mid-stream and under the far bank."""
    far = wx - 2 * T
    depth = min(bank_distance(wx, wy) / 7.0, 2.0) + (noise(wx / 12, wy / 16, 3) - 0.5) * 0.8
    if far < 4:
        depth = 3.0 - far / 4.0
    level = depth + (BAYER[py % 4][px % 4] / 16.0 - 0.5) * 0.35  # dithered only at the steps
    return DEPTH_TONES[max(0, min(3, int(round(level))))]


# J-M: the original (A) colours and cycle with other wave forms. J, sine swells: wavy crest
# lines; K, scale arcs: small staggered crest arcs; L, chop: short dashes with a dark trough
# under each; M, current streaks: thin broken lines along the flow, glinting downstream.
WATER_TROUGH = (20, 40, 58, 255)


def wave_cell(cx, cy):
    def texel(x, y, u, v):
        wx, wy = cx * T + u, cy * T + v
        px, py = (cx - cy) * 16 + x - 16, (cx + cy) * 8 + y
        if WATER == "J":
            yy = py + 2.2 * math.sin(px / 7.0 + py / 23.0)
            if int(math.floor(yy)) % 7 == 0 and hash01(px // 11, int(yy) // 7, 1) < 0.8:
                return WATER_KEYS[(px // 4) % 3]
            return WATER_DEEP
        if WATER == "K":
            row = py // 5
            ox = 5 if row % 2 else 0
            gx = (px + ox) // 10
            if hash01(gx, row, 2) < 0.6:
                dx, dy = (px + ox) % 10 - 4.5, py % 5 - 3.0
                if dy <= 0 and abs(math.hypot(dx / 2.0, dy) - 2.0) < 0.55:
                    return WATER_KEYS[row % 3]
            return WATER_DEEP
        if WATER == "L":
            gx, gy = px // 8, py // 4
            if hash01(gx, gy, 3) < 0.45:
                s0 = int(hash01(gx, gy, 4) * 4)
                ln = 2 + int(hash01(gx, gy, 5) * 3)
                if s0 <= px % 8 < s0 + ln:
                    if py % 4 == 1:
                        return WATER_KEYS[int(hash01(gx, gy, 6) * 3)]
                    if py % 4 == 2:
                        return WATER_TROUGH
            return WATER_DEEP
        if WATER in ("N", "O", "P"):
            # A's diagonal bands, sparser: a wider period, crests broken into pieces. O warps
            # them with noise (still flowing one way) and its cycle runs slower.
            t = wx * 0.75 + wy * 0.25 + px // 7
            if WATER != "N":  # O, P (P: O over I's depth)
                t += (noise(wx / 11, wy / 17, 21) - 0.5) * 9
            band = int(t) % 9
            gap = noise(wx / 5, wy / 9, 22 if WATER == "N" else 23)
            if band < 3 and (px + py) % 3 and gap > (0.38 if WATER == "N" else 0.42):
                return WATER_KEYS[band]
            return depth_tone(wx, wy, px, py) if WATER == "P" else WATER_DEEP
        n = noise(wx / 2.4, wy / 18, 5)
        if n > 0.7:
            return WATER_KEYS[int(wy / 3) % 3]
        if n > 0.64 and (px + py) % 2:
            return WATER_KEYS[0]
        return WATER_DEEP
    return texel


# Q: P's look, but the waves really travel downstream as a tile animation instead of only
# pulsing with the palette cycle: the pattern repeats every FLOW_PERIOD world units along the
# flow (y), and each frame moves it on, two periods a loop mid-stream and one by the banks, so
# the current is faster in the middle. The cycle still makes the crests shimmer.
FLOW_PERIOD, FLOW_FRAMES, FLOW_MS = 36, 36, 140


def pnoise(x, y, seed, period):
    """Value noise that repeats every `period` lattice cells in y."""
    ix, iy = math.floor(x), math.floor(y)
    fx, fy = x - ix, y - iy
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    l = lambda a, b: lattice(a, b % period, seed)
    a = l(ix, iy) + (l(ix + 1, iy) - l(ix, iy)) * fx
    b = l(ix, iy + 1) + (l(ix + 1, iy + 1) - l(ix, iy + 1)) * fx
    return a + (b - a) * fy


def flow_cell(cx, cy, frame):
    def texel(x, y, u, v):
        wx, wy = cx * T + u, cy * T + v
        px, py = (cx - cy) * 16 + x - 16, (cx + cy) * 8 + y
        fast = bank_distance(wx, wy) + (noise(wx / 9, wy / 13, 31) - 0.5) * 8 > 9
        fy = wy - frame * (2 if fast else 1)  # the pattern moves downstream (+y)
        if WATER == "R":
            # A's bands as a function of (wx, fy) alone, so they repeat every 48 along y.
            band = (int(wx * 0.75 + fy * 0.25) + int(math.floor((wx - fy) / 8))) % 6
            if band < 3 and int(math.floor(wx - fy + (wx + fy) / 2)) % 3:
                return WATER_KEYS[band]
            return WATER_DEEP
        if WATER in ("S", "T"):  # T: S over I's depth
            # R, calmer: bands nearer the screen horizontal, a third of the rows lit and broken
            # into pieces, all repeating every 48 along y.
            band = int(wx * 0.5 + fy * 0.375 + (pnoise(wx / 10, fy / 16, 27, 3) - 0.5) * 4) % 9
            gap = pnoise(wx / 6, fy / 12, 26, 4)
            if band < 2 and gap > 0.45 and int(math.floor(wx - fy + (wx + fy) / 2)) % 3:
                return WATER_KEYS[band]
            return depth_tone(wx, wy, px, py) if WATER == "T" else WATER_DEEP
        t = wx * 0.75 + fy * 0.25 + (pnoise(wx / 12, fy / 12, 23, 3) - 0.5) * 9
        band = int(t) % 9
        gap = pnoise(wx / 5, fy / 9, 24, 4)
        if band < 3 and (px + py) % 3 and gap > 0.42:
            return WATER_KEYS[band]
        return depth_tone(wx, wy, px, py)
    return texel


FLAG_SHADES = [(64, 60, 70, 255), (76, 72, 80, 255), (88, 84, 90, 255), (102, 96, 100, 255)]
MORTAR = (40, 38, 46, 255)


def flag_texel(seed):
    """Diamond paving: four pavers per cell along the iso grid, each its own shade, with dark
    mortar between them and a lit north-west edge."""
    r = random.Random(seed)
    shades = [r.randrange(1, 4) for _ in range(4)]

    def texel(x, y, u, v):
        pu, pv = u % 8, v % 8
        if pu < 0.9 or pv < 0.9:
            return MORTAR
        k = shades[int(u // 8) * 2 + int(v // 8)]
        if pu < 1.9 or pv < 1.9:
            k = min(3, k + 1)
        elif pu > 7.0 or pv > 7.0:
            k = max(0, k - 1)
        if r.random() < 0.06:
            k = max(0, k - 1)
        return FLAG_SHADES[k]
    return texel


SLAB = [(70, 66, 76, 255), (92, 88, 96, 255), (114, 108, 114, 255), (132, 126, 130, 255)]


def slab_texel(seed):
    """The ledge's top: one big worn slab per cell, lit along its north-west edges."""
    r = random.Random(seed)

    def texel(x, y, u, v):
        if u < 1 or v < 1:
            return SLAB[3]
        if u > 15 or v > 15:
            return SLAB[0]
        k = 2 if r.random() > 0.12 else 1
        if abs(u - v - 3 * seed) < 0.6 and 4 < u < 12:
            k = 0  # a crack
        return SLAB[k]
    return texel


ground_tiles = ([diamond(None, water_texel)] + [diamond(None, flag_texel(i)) for i in range(4)] +
                [diamond(None, slab_texel(i)) for i in range(2)])
FIRST_CELL_TILE = len(ground_tiles)
river_cells = [(x, y) for y in range(H) for x in range(W) if is_river(x, y)]
POND_LOOK = WATER in ("E", "F", "G", "H")
ring_anims = {}
if WATER in ("Q", "R", "S", "T"):
    if WATER in ("R", "S", "T"):
        FLOW_PERIOD = FLOW_FRAMES = 48
    if WATER in ("S", "T"):
        FLOW_MS = 240
    ground_tiles[FIRST_CELL_TILE:] = [diamond(None, flow_cell(x, y, 0)) for x, y in river_cells]
    for i, (x, y) in enumerate(river_cells):
        ids = [FIRST_CELL_TILE + i]
        for f in range(1, FLOW_FRAMES):
            ids.append(len(ground_tiles))
            ground_tiles.append(diamond(None, flow_cell(x, y, f)))
        ring_anims[ids[0]] = ids
if WATER == "I":
    ground_tiles[FIRST_CELL_TILE:] = [diamond(None, depth_cell(x, y)) for x, y in river_cells]
if WATER in ("J", "K", "L", "M", "N", "O", "P"):
    ground_tiles[FIRST_CELL_TILE:] = [diamond(None, wave_cell(x, y)) for x, y in river_cells]
if WATER != "A":
    ground_tiles += [diamond(None, (pond_cell if POND_LOOK else water_cell)(x, y))
                     for x, y in river_cells]
for x, y in river_cells:
    if (x, y) in RINGS:
        ids = [FIRST_CELL_TILE + river_cells.index((x, y))]
        for f in range(1, RING_FRAMES):
            ids.append(len(ground_tiles))
            ground_tiles.append(diamond(None, pond_cell(x, y, f)))
        ring_anims[ids[0]] = ids
if POND_LOOK:  # frame 0 of a ringed cell is its tile drawn at step 0
    for (x, y), _ in RINGS.items():
        i = FIRST_CELL_TILE + river_cells.index((x, y))
        ground_tiles[i] = diamond(None, pond_cell(x, y, 0))
GROUND_COLUMNS = 64 if len(ground_tiles) > 64 else len(ground_tiles)
grid = Image.new("RGBA", (32 * GROUND_COLUMNS, 16 * -(-len(ground_tiles) // GROUND_COLUMNS)))
for i, t in enumerate(ground_tiles):
    grid.paste(t, (32 * (i % GROUND_COLUMNS), 16 * (i // GROUND_COLUMNS)))
grid.save(OUT / "ground.png")
write_json(OUT / "ground.tsj", tileset("ground", "ground.png", 32, 16, len(ground_tiles), [
    {"id": 0, "properties": [prop("name", "water"), prop("water", True, "bool"),
                             prop("cycle", 1, "int")]}] + [
    {"id": i, "properties": [prop("name", f"flagstones {i}")]} for i in range(1, 5)] + [
    {"id": i, "properties": [prop("name", f"ledge slab {i - 5}")]} for i in range(5, 7)] + [
    dict({"id": i, "properties": [prop("water", True, "bool"), prop("cycle", 1, "int")]},
         **({"animation": [{"tileid": t, "duration": FLOW_MS if WATER in ("Q", "R", "S", "T") else 90}
                          for t in ring_anims[i]]}
            if i in ring_anims else {}))
    for i in range(FIRST_CELL_TILE, len(ground_tiles))]))

# --- Ground cover: a brush to paint with, and the items it scatters. ------------------------
diamond((90, 140, 70, 140)).save(OUT / "brush.png")
write_json(OUT / "brush.tsj", tileset("cover brush", "brush.png", 32, 16, 1, []))

GRASS_SHADES = [(40, 62, 44, 255), (56, 82, 52, 255), (78, 102, 60, 255), (104, 120, 70, 255)]
items = []
for variant in range(4):  # grass tufts: blades fanning out, darker at the root
    img = Image.new("RGBA", (8, 8), (0, 0, 0, 0))
    blades = 3 + variant % 2
    for b in range(blades):
        x0 = 1 + b * 2 - (variant % 2)
        lean = (b - blades // 2) * 0.35
        height = 4 + (b + variant) % 4
        for k in range(height):
            px = int(round(x0 + 1 + lean * k))
            if 0 <= px < 8:
                img.putpixel((px, 7 - k), GRASS_SHADES[min(3, k * 4 // height + (variant & 1))])
    items.append((img, 4.0, 0.6, 3.0))
for petal in [(170, 140, 190, 255), (200, 186, 120, 255)]:  # flowers on a stalk
    img = Image.new("RGBA", (8, 8), (0, 0, 0, 0))
    for k in range(4):
        img.putpixel((4, 7 - k), GRASS_SHADES[1])
    for dx, dy in ((0, -1), (-1, 0), (1, 0), (0, 1)):
        img.putpixel((4 + dx, 3 + dy), petal)
    img.putpixel((4, 3), (230, 210, 140, 255))
    items.append((img, 0.6, 0.5, 2.0))
pebble = Image.new("RGBA", (8, 8), (0, 0, 0, 0))  # a pebble: no sway
for x, y, c in ((3, 6, (96, 92, 98)), (4, 6, (120, 116, 118)), (3, 7, (70, 66, 74)),
                (4, 7, (84, 80, 88)), (5, 7, (70, 66, 74))):
    pebble.putpixel((x, y), c + (255,))
items.append((pebble, 0.5, 0.0, 0.0))
strip([i[0] for i in items]).save(OUT / "cover_items.png")
data = tileset("meadow", "cover_items.png", 8, 8, len(items), [
    {"id": i, "properties": [prop("weight", w, "float"), prop("sway", s, "float"),
                             prop("bend", b, "float")]}
    for i, (_, w, s, b) in enumerate(items)])
write_json(OUT / "meadow.tsj", data)

# --- Prop art. --------------------------------------------------------------------------------
LEAF = [(22, 36, 38, 255), (30, 50, 44, 255), (42, 66, 50, 255), (62, 86, 58, 255),
        (86, 104, 66, 255)]
BARK = [(34, 28, 32, 255), (52, 42, 44, 255), (72, 58, 52, 255)]


def blob_tree(w, h, crown_cx, crown_cy, rx, ry, trunk_w, seed):
    r = random.Random(seed)
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    cx = w // 2
    for y in range(int(crown_cy), h):  # the trunk, lit from the west (screen left)
        for x in range(cx - trunk_w // 2, cx + (trunk_w + 1) // 2):
            img.putpixel((x, y), BARK[2] if x == cx - trunk_w // 2 else BARK[1 if x < cx + 1 else 0])
    for x in (cx - trunk_w // 2 - 1, cx + trunk_w // 2 + 1):  # roots
        img.putpixel((x, h - 1), BARK[0])
    # The crown: clusters, shaded by how far they face up and west.
    clusters = [(crown_cx + r.uniform(-rx, rx) * 0.75, crown_cy + r.uniform(-ry, ry) * 0.7,
                 r.uniform(4.0, 6.5)) for _ in range(14)]
    for y in range(h):
        for x in range(w):
            best = None
            for (ccx, ccy, cr) in clusters:
                d = math.hypot(x + 0.5 - ccx, (y + 0.5 - ccy) * 1.15)
                if d < cr and (best is None or ccy + cr * 0.4 > best[1] + best[2] * 0.4):
                    best = (ccx, ccy, cr, d)
            if best is None:
                continue
            ccx, ccy, cr, d = best
            nx, ny = (x + 0.5 - ccx) / cr, (y + 0.5 - ccy) / cr
            light = -0.7 * nx - 0.8 * ny + 0.25 * (1 - d / cr)
            light += (crown_cy - ccy) / (ry * 3)  # the top of the crown catches more sky
            k = 2 + int(math.floor(light * 2.2 + r.uniform(-0.35, 0.35)))
            img.putpixel((x, y), LEAF[max(0, min(4, k))])
    return img


def pine(w, h, seed):
    r = random.Random(seed)
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    cx = w / 2
    for y in range(h - 6, h):
        for x in range(int(cx) - 1, int(cx) + 1):
            img.putpixel((x, y), BARK[1 if x < cx else 0])
    tiers = 4
    for y in range(h - 5):
        t = y / (h - 5)
        tier = min(tiers - 1, int(t * tiers))
        local = t * tiers - tier
        half = (1.5 + tier * 2.5) * (0.4 + 0.6 * local) + 1.0
        for x in range(w):
            dx = x + 0.5 - cx
            if abs(dx) > half + r.uniform(-0.5, 0.5):
                continue
            light = -dx / max(half, 1.0) * 0.9 + (0.5 - local) * 0.6
            k = 2 + int(math.floor(light * 1.6 + r.uniform(-0.4, 0.4)))
            img.putpixel((x, y), LEAF[max(0, min(4, k)) if k < 4 else 3])
    return img


blob_tree(40, 56, 20, 22, 14, 14, 4, 1).save(ART / "tree.png")
blob_tree(34, 46, 17, 18, 11, 11, 3, 2).save(ART / "tree_small.png")
pine(22, 50, 3).save(ART / "pine.png")

STONE = [(44, 42, 54, 255), (62, 60, 72, 255), (84, 80, 92, 255), (110, 104, 114, 255),
         (134, 126, 132, 255)]
MOSS = (64, 80, 56, 255)


def standing_stone(w, h, seed):
    r = random.Random(seed)
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    for y in range(h):
        t = y / h
        half = w / 2 - 1 + (0.8 if t > 0.25 else -1.5 + t * 8)
        for x in range(w):
            dx = x + 0.5 - w / 2
            if abs(dx) > half:
                continue
            k = 2 + (1 if dx < -half / 3 else 0) - (1 if dx > half / 3 else 0)
            k += 1 if y < 3 and dx < 0 else 0
            if r.random() < 0.08:
                k -= 1
            img.putpixel((x, y), STONE[max(0, min(4, k))])
            if y > h - 4 and r.random() < 0.4:
                img.putpixel((x, y), MOSS)
    return img


standing_stone(9, 18, 4).save(ART / "standing_stone.png")
rock = Image.new("RGBA", (10, 6), (0, 0, 0, 0))
for y in range(6):
    for x in range(10):
        if ((x - 4.5) / 5) ** 2 + ((y - 4.5) / 4) ** 2 < 1:
            rock.putpixel((x, y), STONE[3 if y < 2 and x < 6 else (2 if x < 6 else 1)])
rock.save(ART / "rock.png")

CLAY = [(58, 36, 34, 255), (92, 56, 44, 255), (128, 78, 56, 255), (160, 104, 72, 255)]


def pot(w, h, wide):
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    for y in range(h):
        t = y / (h - 1)
        if y <= 1:
            half = w / 2 - 2  # the rim
        else:
            half = (w / 2 - 0.5) * math.sin(min(1.0, 0.25 + t * (1.1 if wide else 0.9)) * math.pi)
            half = max(half, 2)
        for x in range(w):
            dx = x + 0.5 - w / 2
            if abs(dx) > half:
                continue
            k = 2 + (1 if dx < -half / 3 else 0) - (1 if dx > half / 3 else 0) - (1 if t > 0.8 else 0)
            img.putpixel((x, y), CLAY[max(0, min(3, k))] if y > 0 else CLAY[0])
    return img


pot(8, 10, True).save(ART / "pot.png")
pot(6, 12, False).save(ART / "jar.png")

WOOD = [(52, 38, 34, 255), (84, 62, 48, 255), (116, 88, 62, 255)]


def fence(east):
    """One section of a fence along +x (east) or +y: 8 world units, a post and two rails."""
    img = Image.new("RGBA", (8, 18), (0, 0, 0, 0))
    post = 0 if east else 7
    for y in range(4, 16):
        img.putpixel((post, y), WOOD[1])
    img.putpixel((post, 3), WOOD[2])
    for i in range(8):
        drop = (i if east else 7 - i) // 2
        for rail in (6, 10):
            img.putpixel((i, rail + drop), WOOD[2 if rail == 6 else 1])
            img.putpixel((i, rail + drop + 1), WOOD[0])
    return img


fence(True).save(ART / "fence_x.png")
fence(False).save(ART / "fence_y.png")


def wall(length_cells, height, east, gaps, seed):
    """A ruined chapel wall along +x (east) or +y, one image for the whole segment: coursed
    stone with mortar lines, a broken top, and gaps (along-wall pixel ranges, from the start
    corner) cut through it. The start corner is at the image's bottom left (east) or bottom
    right."""
    r = random.Random(seed)
    run = length_cells * T  # world units, also screen pixels across
    w, h = run, height + run // 2 + 1
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    # The broken top: a height per column, lower toward the ruined end.
    tops = []
    level = height
    for c in range(run):
        if r.random() < 0.18:
            level += r.choice((-3, -2, 2, 3))
        ruin = 1.0 - 0.55 * max(0.0, (c / run - 0.45) / 0.55)
        level = max(height // 3, min(height, level))
        tops.append(int(level * ruin))
    for c in range(run):  # c: pixels along the wall from the start corner
        x = c if east else w - 1 - c
        bottom = h - 1 - (run // 2) + c // 2  # the base drops one row every two columns
        open_from = None
        for (g0, g1, gh) in gaps:  # an opening up to gh pixels high, arched
            if g0 <= c < g1:
                mid, half = (g0 + g1) / 2, (g1 - g0) / 2
                arch = gh - int(round(half - math.sqrt(max(0.0, half * half - (c + 0.5 - mid) ** 2))))
                open_from = arch
        for k in range(tops[c]):
            if open_from is not None and k < open_from:
                continue
            y = bottom - k
            course = k // 4
            brick = (c + (course % 2) * 5) // 10
            mortar = k % 4 == 3 or (c + (course % 2) * 5) % 10 == 0
            shade = 2 + (1 if east else 0)  # the south faces catch more of the evening sky
            if mortar:
                shade -= 1
            elif (brick * 7 + course * 3 + seed) % 5 == 0:
                shade -= 1
            if k >= tops[c] - 1:
                shade += 1  # the broken top edge catches light
            if k < 3 and r.random() < 0.5:
                img.putpixel((x, y), MOSS)
                continue
            img.putpixel((x, y), STONE[max(0, min(4, shade))])
    return img


# The doorways, in world units along each wall from the corner: the walls' colliders leave them
# open (the Collision layer below), so they can be walked through.
DOOR_X, DOOR_Y = (46, 62), (66, 82)
DOOR_HEIGHT = 28  # the arches' height above the ground
wall(8, 40, True, [(*DOOR_X, DOOR_HEIGHT)], 5).save(ART / "chapel_wall_x.png")
wall(7, 36, False, [(*DOOR_Y, DOOR_HEIGHT)], 6).save(ART / "chapel_wall_y.png")

# The wall torch: an iron bracket and the flame's resting frame (the demo adds the flame's
# emissive map and flicker).
torch = Image.new("RGBA", (5, 9), (0, 0, 0, 0))
for y in range(4, 9):
    torch.putpixel((2, y), (40, 34, 36, 255))
torch.putpixel((1, 4), (40, 34, 36, 255))
torch.putpixel((3, 4), (40, 34, 36, 255))
for (x, y, c) in ((2, 0, (255, 220, 140)), (1, 1, (250, 170, 70)), (2, 1, (255, 230, 160)),
                  (3, 1, (240, 140, 50)), (1, 2, (240, 140, 50)), (2, 2, (255, 190, 90)),
                  (3, 2, (220, 110, 40)), (2, 3, (220, 110, 40))):
    torch.putpixel((x, y), c + (255,))
torch.save(ART / "wall_torch.png")

# --- The warm grading LUT for the courtyard zone: shadows toward violet, light toward amber. -
N = 32
lut = Image.new("RGB", (N * N, N))
for b in range(N):
    for g in range(N):
        for rr in range(N):
            c = [rr / (N - 1), g / (N - 1), b / (N - 1)]
            lum = 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]
            c = [lum + (v - lum) * 0.85 for v in c]  # a little less saturated
            shadow, light = (1 - lum) ** 2, lum ** 1.5
            c = [c[0] + 0.05 * light + 0.015 * shadow, c[1] + 0.012 * light,
                 c[2] - 0.05 * light + 0.04 * shadow]
            lut.putpixel((b * N + rr, g), tuple(max(0, min(255, int(round(v * 255)))) for v in c))
lut.save(LUTS / "dusk_warm.png")

# --- Prefabs. ---------------------------------------------------------------------------------


def prefab(name, components):
    write_json(PREFABS / f"{name}.json", {"components": components})


prefab("Hero", {
    "Sprite": {"pivot": [8, 23], "reflect": True},
    "Animator": {"sheet": "../../../sprites/hero/hero.json", "clip": "idle", "direction": "S"},
    "Body": {"radius": 4, "height": 24},
    "PlayerControl": {},
    "BlobShadow": {},
    "RevealFocus": {},
})
TREE_BODY = {"radius": 3, "height": 40, "dynamic": False}
prefab("Tree", {"Sprite": {"image": "../art/tree.png", "pivot": [20, 55], "sway": 1.5,
                           "reveal": True, "reflect": True},
                "Body": TREE_BODY, "SilhouetteShadow": {}})
prefab("SmallTree", {"Sprite": {"image": "../art/tree_small.png", "pivot": [17, 45],
                                "sway": 1.5, "reveal": True, "reflect": True},
                     "Body": TREE_BODY, "SilhouetteShadow": {}})
prefab("Pine", {"Sprite": {"image": "../art/pine.png", "pivot": [11, 49], "sway": 1.0,
                           "reveal": True, "reflect": True},
                "Body": TREE_BODY, "SilhouetteShadow": {}})
prefab("StandingStone", {"Sprite": {"image": "../art/standing_stone.png", "pivot": [4, 17],
                                    "reflect": True},
                         "Body": {"radius": 3, "height": 18, "dynamic": False}})
prefab("Rock", {"Sprite": {"image": "../art/rock.png", "pivot": [5, 5]}})
prefab("Pot", {"Sprite": {"image": "../art/pot.png", "pivot": [4, 9]},
               "Body": {"radius": 3, "height": 10, "dynamic": False}, "BlobShadow": {"radius": 4}})
prefab("Jar", {"Sprite": {"image": "../art/jar.png", "pivot": [3, 11]},
               "Body": {"radius": 2, "height": 12, "dynamic": False}, "BlobShadow": {"radius": 3}})
prefab("FenceX", {"Sprite": {"image": "../art/fence_x.png", "kind": "Segment", "pivot": [0, 15]},
                  "SegmentProp": {"section": 8, "height": 12}})
prefab("FenceY", {"Sprite": {"image": "../art/fence_y.png", "kind": "Segment", "pivot": [7, 15]},
                  "SegmentProp": {"section": 8, "height": 12}})
wx, wy = Image.open(ART / "chapel_wall_x.png"), Image.open(ART / "chapel_wall_y.png")
prefab("ChapelWallX", {"Sprite": {"image": "../art/chapel_wall_x.png", "kind": "Segment",
                                  "pivot": [0, wx.height - 1 - 8 * 8]},
                       "SegmentProp": {"height": 40, "solid": False}})
prefab("ChapelWallY", {"Sprite": {"image": "../art/chapel_wall_y.png", "kind": "Segment",
                                  "pivot": [wy.width - 1, wy.height - 1 - 7 * 8]},
                       "SegmentProp": {"height": 36, "solid": False}})

# --- The map. ---------------------------------------------------------------------------------
# The courtyard is laid out around the spot the screenshot is taken from (FOCUS, a cell): the
# chapel's corner four cells north-west of it, its walls running toward the viewer, the paving
# around it, the ledge five cells south.
FX, FY = 12, 22
heights = [[GRASS] * W for _ in range(H)]
for y in range(H):
    for x in range(W):
        if is_river(x, y):
            heights[y][x] = RIVER
# The forest path, winding south, then west into the courtyard.
px = 18.0
for y in range(0, 21):
    px += math.sin(y * 0.6) * 0.6 - 0.2
    for x in (int(px), int(px) + 1):
        heights[y][x] = DIRT
for x in range(FX + 3, int(px) + 1):
    for y in (FY - 3, FY - 2):
        heights[y][x] = DIRT
# The courtyard's paving and the raised ledge in the foreground.
paving = set()
ledge = set()
for y in range(FY - 4, FY + 4):
    for x in range(FX - 4, FX + 4):
        heights[y][x] = FLAG
        paving.add((x, y))
for y in range(FY + 4, FY + 6):
    for x in range(6, W):
        heights[y][x] = LEDGE
        ledge.add((x, y))
for y in range(FY + 2, FY + 4):  # a grassy rise east of the paving, up to the ledge
    for x in range(FX + 6, W):
        heights[y][x] = GRASS2


def world(cx, cy):
    return {"x": cx * T, "y": cy * T}


oid = [1]


def obj(name, cls, x, y, **extra):
    o = {"id": oid[0], "name": name, "class": cls, "x": x, "y": y, "width": 0, "height": 0,
         "rotation": 0, "visible": True}
    if "polyline" not in extra and "width" not in extra:
        o["point"] = True
    o.update(extra)
    oid[0] += 1
    return o


def at(dx, dy):
    """World units of the point (dx, dy) cells from the focus cell's centre."""
    return (FX + 0.5 + dx) * T, (FY + 0.5 + dy) * T


entities = [obj("hero", "Hero", 17.5 * T, 5.5 * T)]
# The forest: trees on grass, kept off the path, the river and each other.
placed = []
for _ in range(400):
    cx, cy = rng.uniform(5.5, 31.5), rng.uniform(0.5, 14.5)
    if heights[int(cy)][int(cx)] != GRASS or abs(cx - 18.5) < 2.5:
        continue
    if any(math.hypot(cx - a, cy - b) < 2.6 for a, b in placed):
        continue
    placed.append((cx, cy))
    cls = rng.choice(("Tree", "Tree", "SmallTree", "Pine"))
    entities.append(obj(f"tree {len(placed)}", cls, cx * T, cy * T))
# Trees along the river, reflected in it, and a dark one behind the chapel.
for cx, cy, cls in ((6.6, 16.5, "Tree"), (6.4, 21.0, "Pine"), (6.8, 25.0, "SmallTree"),
                    (7.4, 15.2, "Tree")):
    entities.append(obj("river tree", cls, cx * T, cy * T))
# The far bank's trees, mirrored in the river below them.
for cy in (3.0, 8.5, 13.0, 18.5, 22.0, 26.5, 30.0):
    entities.append(obj("far bank tree", rng.choice(("Pine", "Tree", "SmallTree")),
                        rng.uniform(0.6, 1.4) * T, cy * T))
# Standing stones and rocks.
for dx, dy in ((2.2, -1.2), (-2.0, 2.6), (6.0, -2.5)):
    entities.append(obj("standing stone", "StandingStone", *at(dx, dy)))
for cx, cy in ((12.0, 12.5), (25.0, 8.0)):
    entities.append(obj("standing stone", "StandingStone", cx * T, cy * T))
for dx, dy in ((-1.3, 2.4), (4.6, 0.5), (-6.0, -1.0), (1.4, -2.4)):
    entities.append(obj("rock", "Rock", *at(dx, dy)))
for cx, cy in ((9.3, 10.2), (20.6, 13.0)):
    entities.append(obj("rock", "Rock", cx * T, cy * T))
# Pots and jars along the chapel's east wall and by the fence.
for dx, dy, cls in ((-2.6, -1.8, "Pot"), (-2.7, -1.1, "Jar"), (-2.5, 2.3, "Pot"),
                    (-0.6, -2.6, "Jar"), (2.4, 2.4, "Pot"), (1.8, 2.8, "Jar")):
    entities.append(obj("pot", cls, *at(dx, dy)))

CX, CY = (FX - 3) * T, (FY - 3) * T  # the chapel's corner
segments = [
    obj("chapel wall, south face", "ChapelWallX", CX, CY,
        polyline=[{"x": 0, "y": 0}, {"x": 8 * T, "y": 0}]),
    obj("chapel wall, east face", "ChapelWallY", CX, CY,
        polyline=[{"x": 0, "y": 0}, {"x": 0, "y": 7 * T}]),
    obj("fence east", "FenceY", (FX + 3.5) * T, (FY - 1) * T,
        polyline=[{"x": 0, "y": 0}, {"x": 0, "y": 5 * T}]),
    obj("fence south", "FenceX", (FX - 2) * T, (FY + 3.3) * T,
        polyline=[{"x": 0, "y": 0}, {"x": 5 * T, "y": 0}]),
]

# The walls' colliders on either side of each doorway, from the courtyard's ground (level 1).
WALL_Z = {"zBottom": 16, "zTop": 56}


def wall_piece(name, x0, y0, x1, y1, z=WALL_Z):
    return obj(name, "", x0, y0, polyline=[{"x": 0, "y": 0}, {"x": x1 - x0, "y": y1 - y0}],
               properties=[prop(k, v, "float") for k, v in z.items()])


# Over each doorway the arch is solid: a 24-high hero walks under it but cannot jump through.
LINTEL_Z = {"zBottom": WALL_Z["zBottom"] + DOOR_HEIGHT, "zTop": WALL_Z["zTop"]}


colliders = [
    wall_piece("south wall, west of the door", CX, CY, CX + DOOR_X[0], CY),
    wall_piece("south wall, east of the door", CX + DOOR_X[1], CY, CX + 8 * T, CY),
    wall_piece("east wall, north of the door", CX, CY, CX, CY + DOOR_Y[0]),
    wall_piece("east wall, south of the door", CX, CY + DOOR_Y[1], CX, CY + 7 * T),
    wall_piece("south door arch", CX + DOOR_X[0], CY, CX + DOOR_X[1], CY, LINTEL_Z),
    wall_piece("east door arch", CX, CY + DOOR_Y[0], CX, CY + DOOR_Y[1], LINTEL_Z),
]

TORCH = (CX + 2.5 * T, CY + 1)
lights = [obj("wall torch", "", TORCH[0], TORCH[1] + 2, properties=[
    prop("color", "#ffffa050", "color"), prop("radius", 96, "float"),
    prop("intensity", 2.4, "float"), prop("flicker", 0.3, "float"),
    prop("height", 22, "float")])]
showcase = [obj("glow tree", "GlowTree", *at(-2.2, 1.2)),
            obj("wall torch", "WallTorch", TORCH[0], TORCH[1])]


def zone(name, x0, y0, x1, y1, priority, fade, props):
    return obj(name, "", x0 * T, y0 * T, width=(x1 - x0) * T, height=(y1 - y0) * T,
               properties=[prop("priority", priority, "int"), prop("fade", fade, "float")] + props)


zones = [
    zone("forest", 5, 0, W, 15, 1, 40, [
        prop("ambient", 0.5, "float"), prop("groundColor", "#ff26342a", "color"),
        prop("skyColor", "#ff56687a", "color"), prop("sunIntensity", 0.45, "float"),
        prop("fogDensity", 0.15, "float"), prop("fogColor", "#ff5e7a6c", "color"),
        prop("fogHeight", 22, "float"), prop("leaves", 0.35, "float"),
        prop("vignetteStrength", 0.55, "float"), prop("cloudCover", 0.0, "float")]),
    zone("courtyard", 6, 15.5, 24, H, 1, 40, [
        prop("gradeLutB", "luts/dusk_warm.png"), prop("gradeBlend", 1.0, "float"),
        prop("ambient", 0.65, "float"), prop("skyColor", "#ff8a7c9a", "color"),
        prop("groundColor", "#ff3a3040", "color"), prop("vignetteStrength", 0.5, "float"),
        prop("bloomIntensity", 0.7, "float")]),
    zone("river", 1.5, 0, 6, H, 2, 24, [
        prop("fogDensity", 0.0, "float"),
        prop("fogColor", "#ff7a8aa4", "color"), prop("wetness", 0.4, "float")]),
]

HG = 1
WG = HG + len(HEIGHTS)
TG = WG + len(ground_tiles)
terrain_count = json.loads((OUT.parent / "demo_m4" / "terrain.tsj").read_text())["tilecount"]
BG = TG + terrain_count
CG = BG + 1
height_cells = [HG + heights[y][x] for y in range(H) for x in range(W)]
ground_cells = []
for y in range(H):
    for x in range(W):
        if heights[y][x] == RIVER:
            ground_cells.append(WG if WATER == "A" else
                                WG + FIRST_CELL_TILE + river_cells.index((x, y)))
        elif (x, y) in paving:
            ground_cells.append(WG + 1 + (x * 7 + y * 3) % 4)
        elif (x, y) in ledge:
            ground_cells.append(WG + 5 + (x + y) % 2)
        else:
            ground_cells.append(0)
cover_cells = []
for y in range(H):
    for x in range(W):
        cover_cells.append(BG if heights[y][x] in (GRASS, GRASS2) else 0)


def tile_layer(lid, name, cls, data, props=None):
    layer = {"id": lid, "name": name, "class": cls, "type": "tilelayer", "x": 0, "y": 0,
             "width": W, "height": H, "opacity": 1, "visible": True, "data": data}
    if props:
        layer["properties"] = props
    return layer


def object_layer(lid, name, cls, objs):
    return {"id": lid, "name": name, "class": cls, "type": "objectgroup", "x": 0, "y": 0,
            "opacity": 1, "visible": True, "draworder": "topdown", "objects": objs}


write_json(OUT / "demo_m8.tmj", {
    "type": "map", "version": "1.10", "tiledversion": "1.12.0", "orientation": "isometric",
    "renderorder": "right-down", "infinite": False, "width": W, "height": H,
    "tilewidth": 32, "tileheight": 16, "nextlayerid": 10, "nextobjectid": oid[0],
    "properties": [prop("levelHeight", 16, "int"), prop("coverSeed", 8, "int"),
                   prop("waterCycle", " ".join("#%02x%02x%02x" % k[:3] for k in WATER_CYCLE[0])),
                   prop("waterCycleSeconds", WATER_CYCLE[1], "float")],
    "tilesets": [{"firstgid": HG, "source": "heights.tsj"},
                 {"firstgid": WG, "source": "ground.tsj"},
                 {"firstgid": TG, "source": "../demo_m4/terrain.tsj"},
                 {"firstgid": BG, "source": "brush.tsj"}],
    "layers": [
        tile_layer(1, "Height", "Height", height_cells),
        tile_layer(2, "Ground", "Ground", ground_cells),
        tile_layer(3, "Grass", "GroundCover", cover_cells,
                   [prop("set", "meadow.tsj", "file"), prop("density", 6, "float")]),
        object_layer(4, "Entities", "Entities", entities),
        object_layer(5, "Walls and fences", "Segment", segments),
        object_layer(6, "Lights", "Lights", lights),
        object_layer(7, "Zones", "Zones", zones),
        object_layer(8, "Showcase", "Showcase", showcase),
        object_layer(9, "Wall collision", "Collision", colliders),
    ]})
print(f"wrote demo_m8.tmj: {len(entities)} entities, {len(zones)} zones")
