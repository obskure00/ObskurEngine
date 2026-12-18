"""Generate three original 48 px material studies on matching rounded forms."""

import json
import math
from pathlib import Path
from random import Random

from PIL import Image

root = Path(__file__).parent
rng = Random(181)
size = (144, 48)
layers = {
    suffix: Image.new("RGBA", size)
    for suffix in (
        "",
        "@normal",
        "@emissive",
        "@depth",
        "@occlusion",
        "@roughness",
        "@specular",
    )
}


def put(name, value):
    layers["@" + name].putpixel(point, (value, value, value, 255))


for kind in range(3):
    for y in range(48):
        for x in range(48):
            u, v = (x - 23.5) / 21, (y - 23.5) / 21
            r = math.hypot(u, v)
            if r > 1:
                continue
            point = (48 * kind + x, y)
            z = math.sqrt(1 - r * r)
            nx, ny = u, v
            # Recessed rim and a small luminous registration mark.
            groove = 0.82 < r < 0.89
            mark = abs(x - 23.5) + abs(y - 6) < 2
            if kind == 0:  # slate with a branching fissure
                seam = x == round(12 + 0.25 * y + 2 * math.sin(y * 0.6)) or (
                    y < 25 and x + y == 40
                )
                base = (78, 96, 122)
                grain = rng.choice((-12, -5, 0, 0, 4, 8))
                nx += grain / 200
                rough, spec = 118 + grain, 68
                groove |= seam
            elif kind == 1:  # folded cloth
                base = (155, 44, 64)
                fold = math.sin(0.49 * x + 0.16 * y)
                nx += 0.24 * fold
                grain = (5 if (x + y) % 2 else -5) - round(11 * fold)
                rough, spec = 242, 4
            else:  # polished bronze
                base = (169, 110, 53)
                grain = 14 if 0.71 < r < 0.75 else 0
                rough, spec = 20, 214
            if groove:
                nx *= 0.55
                ny *= 0.55
            scale = math.sqrt(nx * nx + ny * ny + z * z)
            color = tuple(round((c + grain) * (0.46 if groove else 1)) for c in base)
            layers[""].putpixel(point, (*color, 255))
            layers["@normal"].putpixel(
                point, (*(round(127.5 + 127.5 * a / scale) for a in (nx, ny, z)), 255)
            )
            put("depth", 128 + round(z * 6))
            put("occlusion", 48 if groove else 255)
            put("roughness", 225 if groove else rough)
            put("specular", 0 if groove else spec)
            if mark:
                layers["@emissive"].putpixel(point, (255, 187, 94, 255))

for suffix, image in layers.items():
    image.save(root / f"study{suffix}.png")
sheet = {
    "meta": {"image": "study.png", "size": {"w": 144, "h": 48}},
    "frames": [{"frame": {"x": 0, "y": 0, "w": 144, "h": 48}, "duration": 100}],
}
(root / "study.json").write_text(json.dumps(sheet, indent=2) + "\n")
