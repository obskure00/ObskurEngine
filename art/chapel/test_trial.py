"""Check authored data, then optionally play through the sample plan with the real player tests."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

import trial
from painterly import ART, BASE, read, save

EXAMPLE = trial.HERE / "example.json"


class Trial(unittest.TestCase):
    def test_both_layouts_and_costumes(self):
        example = read(EXAMPLE)
        for plan in [
            example,
            read(trial.HERE / "doom.json"),
            dict(
                example,
                layout="nave",
                costume="Merchant",
                decoration="Lantern",
                wardenHp=20,
            ),
            dict(example, layout="nave", decoration="Stone", wardenHp=28),
        ]:
            with self.subTest(plan=plan), tempfile.TemporaryDirectory() as tmp:
                design = Path(tmp) / "draft.json"
                costume = plan["costume"]
                design.write_text(json.dumps(plan), encoding="utf-8-sig")
                out = Path(tmp) / "test run"
                trial.build(design, out)
                self.assertEqual(read(out / "design.json"), plan)
                for style in ("Classic", "Painterly"):
                    root = out / style
                    self.assertEqual(
                        read(root / "game.json")["title"],
                        "Chapel Trial " + plan["room"],
                    )
                    npc = read(root / "data/npcs/keeper.json")["keeper"]
                    self.assertEqual(npc["name"], plan["keeper"])
                    self.assertEqual(
                        read(root / "data/items/memory.json")["keepsake"]["name"],
                        plan["gift"],
                    )
                    stats = read(root / "data/enemies/records.json")["warden"]["stats"]
                    self.assertEqual(stats, f"hp {plan['wardenHp']}, attack 6")
                    for file in ("keeper.ink", npc["story"]):
                        text = (root / file).read_text(encoding="utf8")
                        self.assertIn(plan["gift"], text)
                        self.assertIn(plan["room"], text)
                    keeper = read(root / "prefabs/Keeper.json")["components"]
                    original = read(root / "prefabs" / (costume + ".json"))[
                        "components"
                    ]
                    self.assertEqual(keeper["Sprite"], original["Sprite"])
                    self.assertEqual(keeper["Interactable"]["kind"], "talk")
                    self.assertEqual(keeper["Npc"]["def"], "keeper")
                    self.assertEqual(
                        set(read(root / "prefabs/MemorySign.json")["components"]),
                        {"Sprite"},
                    )
                    room = read(root / "maps/memory.tmj")
                    ids = [
                        o["id"]
                        for layer in room["layers"]
                        for o in layer.get("objects", [])
                    ]
                    self.assertEqual(len(ids), len(set(ids)))
                    self.assertLess(max(ids), room["nextobjectid"])
                    kinds = [o["type"] for o in trial.entities(room)]
                    self.assertEqual(kinds.count("Warp"), 1)
                    self.assertEqual(kinds.count("Keeper"), 1)
                    self.assertEqual("Runner" in kinds, plan["layout"] == "nave")
                    self.assertEqual("EmberTree" in kinds, plan["layout"] == "cloister")
                    # The templates already have scenery of their own. Check
                    # the new pair beside the keeper, not the room-wide count.
                    for position in [(123, 157), (157, 191)]:
                        props = [
                            o["type"]
                            for o in trial.entities(room)
                            if (o["x"], o["y"]) == position
                        ]
                        self.assertEqual(props, [plan["decoration"]])
                    self.assertTrue(
                        set(kinds).isdisjoint({"Marker", "Scribe", "Merchant"})
                    )
                    for path in ("maps/nave.tmj", "maps/memory.tmj", "keeper.ink.json"):
                        self.assertEqual(
                            (root / path).read_bytes(),
                            (out / "Classic" / path).read_bytes(),
                        )

    def test_reject_bad_plan_before_creating_output(self):
        with tempfile.TemporaryDirectory() as tmp:
            design = Path(tmp) / "design.json"
            out = Path(tmp) / "test"
            plan = read(EXAMPLE)
            for key, value in [
                ("gift", ""),
                ("gift", "ribbon#tag"),
                ("keeper", "a" * 19),
                ("room", "Line\nbreak"),
                ("room", None),
                ("layout", "Benedicti"),
                ("layout", "../maps"),
                ("decoration", "Warp"),
                ("costume", "Unknown"),
                ("wardenHp", 0),
                ("wardenHp", 20.0),
                ("wardenHp", True),
                ("unexpected", 1),
            ]:
                with self.subTest(key=key, value=value):
                    save(design, {**plan, key: value})
                    with self.assertRaises(ValueError):
                        trial.build(design, out)
                    self.assertFalse(out.exists())
            for invalid in ("[]", "{}", "{"):
                design.write_text(invalid, encoding="utf8")
                with self.assertRaises(ValueError):
                    trial.build(design, out)
                self.assertFalse(out.exists())

    def test_protect_sources_and_previous_work(self):
        for src in (ART, BASE, trial.HERE):
            with self.assertRaises(ValueError):
                trial.build(EXAMPLE, src / "nested")
        with tempfile.TemporaryDirectory() as tmp:
            existing = Path(tmp) / "design.json"
            existing.write_text("keep", encoding="utf8")
            with self.assertRaises(FileExistsError):
                trial.build(EXAMPLE, Path(tmp))
            self.assertEqual(existing.read_text(encoding="utf8"), "keep")


def exercise(cook, runner):
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / "trial"
        trial.build(EXAMPLE, out)
        for style in ("Classic", "Painterly"):
            subprocess.run(
                [cook, "validate", out / style], cwd=BASE.parents[1], check=True
            )
        subprocess.run(
            [runner, "-tc=*Silent Chapel: side room*"],
            env=dict(os.environ, OBSKUR_CHAPEL_TRIAL=str(out)),
            check=True,
        )


if __name__ == "__main__":
    if sys.argv[1:2] == ["--play"]:
        exercise(*sys.argv[2:])
    else:
        unittest.main()
