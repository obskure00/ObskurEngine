"""Make two editable Silent Chapel projects from one designer's side-room plan."""

import argparse
import json
from pathlib import Path
import re
import shutil

import painterly

HERE = Path(__file__).resolve().parent / "trial"
CHOICES = {
    "layout": ("cloister", "nave"),
    "decoration": ("Heather", "Lantern", "Stone"),
    "costume": ("Scribe", "Merchant"),
    "wardenHp": (20, 24, 28),
}


def read_design(path):
    plan = json.loads(path.read_text(encoding="utf-8-sig"))
    labels = {"room", "keeper", "gift"}
    fields = labels | CHOICES.keys()
    if not isinstance(plan, dict) or plan.keys() != fields:
        raise ValueError("Expected exactly " + ", ".join(sorted(fields)))
    for key, choices in CHOICES.items():
        if type(plan[key]) is not type(choices[0]) or plan[key] not in choices:
            raise ValueError(f"{key} must be one of {choices}")
    # These short display labels also occupy plain text inside Ink.
    for key in labels:
        if not isinstance(plan[key], str) or not re.fullmatch(
            r"[A-Za-z](?:[A-Za-z ]{0,16}[A-Za-z])?", plan[key]
        ):
            raise ValueError(f"{key} needs 1-18 English letters or internal spaces")
    return plan


def entities(room):
    return next(layer for layer in room["layers"] if layer["name"] == "Entities")[
        "objects"
    ]


def place(room, kind, x, y, **properties):
    obj_id = room["nextobjectid"]
    obj = dict(
        id=obj_id, name=f"{kind.lower()}{obj_id}", type=kind, x=x, y=y, visible=True
    )
    if kind == "Warp":
        obj.update(width=20, height=20)
    else:
        obj["point"] = True
    if properties:
        obj["properties"] = [
            dict(name=k, type="int" if isinstance(v, int) else "string", value=v)
            for k, v in properties.items()
        ]
    entities(room).append(obj)
    room["nextobjectid"] += 1


def connect(maps, plan):
    room = painterly.read(maps / (plan["layout"] + ".tmj"))
    objects = entities(room)
    # Keep the template's walls and scenery, never its story or exits.
    remove = {"Warp", "Marker", "Scribe", "Merchant"}
    objects[:] = [
        o for o in objects if o["type"] not in remove and (o["x"], o["y"]) != (182, 118)
    ]
    place(
        room,
        "Warp",
        89,
        211,
        targetMap="nave.tmj",
        targetSpawn="start",
        transition="fade",
    )
    place(room, "Keeper", 133, 181)
    for x, y in ((123, 157), (157, 191)):
        place(room, plan["decoration"], x, y)
    painterly.save(maps / "memory.tmj", room)
    nave = painterly.read(maps / "nave.tmj")
    # An unbound bell marks the north exit. Only the crypt bell runs Lua.
    sign = next(
        o
        for o in entities(nave)
        if o["type"] == "Lantern" and (o["x"], o["y"]) == (104, 170)
    )
    sign["type"] = "MemorySign"
    place(
        nave,
        "Warp",
        94,
        160,
        targetMap="memory.tmj",
        targetSpawn="start",
        transition="fade",
    )
    painterly.save(maps / "nave.tmj", nave)


def apply(root, plan):
    game = painterly.read(root / "game.json")
    game["title"] = "Chapel Trial " + plan["room"]
    painterly.save(root / "game.json", game)
    connect(root / "maps", plan)
    bell = painterly.read(root / "prefabs/Bell.json")
    painterly.save(
        root / "prefabs/MemorySign.json",
        {"components": {"Sprite": bell["components"]["Sprite"]}},
    )
    keeper = painterly.read(root / "prefabs/Scribe.json")
    costume = painterly.read(root / "prefabs" / (plan["costume"] + ".json"))
    components = keeper["components"]
    components["Npc"]["def"] = "keeper"
    components["Sprite"] = costume["components"]["Sprite"]
    components.pop("Backdrop", None)
    painterly.save(root / "prefabs/Keeper.json", keeper)
    painterly.save(
        root / "data/npcs/keeper.json",
        {"keeper": dict(name=plan["keeper"], story="keeper.ink.json", knot="keeper")},
    )
    painterly.save(
        root / "data/items/memory.json",
        {"keepsake": dict(name=plan["gift"], category="key", stackSize=1)},
    )
    # Only replace literal display text. Preserve the compiler's Ink structure.
    for name in ("keeper.ink", "keeper.ink.json"):
        text = (HERE / name).read_text(encoding="utf8")
        text = text.replace("ROOM_LABEL", plan["room"]).replace(
            "GIFT_LABEL", plan["gift"]
        )
        (root / name).write_text(text, encoding="utf8")
    enemies = root / "data/enemies/records.json"
    data = painterly.read(enemies)
    data["warden"]["stats"] = f"hp {plan['wardenHp']}, attack 6"
    painterly.save(enemies, data)


def build(design, destination):
    plan = read_design(design)
    target = destination.resolve()
    for source in (painterly.BASE, painterly.ART, HERE):
        if target == source or source in target.parents:
            raise ValueError("Choose a fresh folder outside the source projects")
    target.mkdir(parents=True)
    painterly.save(target / "design.json", plan)
    for style in ("Classic", "Painterly"):
        project = target / style
        if style == "Classic":
            shutil.copytree(painterly.BASE, project)
        else:
            painterly.stage(project)
        apply(project, plan)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("design", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    try:
        build(args.design, args.out)
    except (OSError, ValueError) as error:
        parser.error(str(error))
