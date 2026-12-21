"""Checks for the artist workflow. Uses committed art and no external programs."""

import shutil
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import actor

SOURCE = actor.HERE / "sedge"


class ActorTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.pack = self.root / "sample art"
        shutil.copytree(SOURCE / "export", self.pack)

    def test_river_uses_a_matching_mounted_and_foot_pack(self):
        for stem in ("mare", "mounted", "sedge"):
            for ext in ("png", "json"):
                name = f"{stem}.{ext}"
                self.assertEqual(
                    (self.pack / name).read_bytes(),
                    (actor.RIVER / "sprites" / name).read_bytes(),
                )

    def test_preview_poses_and_source_isolation(self):
        original = (actor.RIVER / "prefabs/Rider.json").read_bytes()
        for pose in actor.POSES:
            out = self.root / pose
            actor.stage(self.pack, out, pose)
            player = actor.read(out / "prefabs/Rider.json")["components"]
            self.assertEqual(player["Animator"]["clip"], pose)
            self.assertEqual("Saddle" in player, pose == "ride")
            self.assertNotIn("PersonalMount", player)
            self.assertEqual(
                player["PlayerControl"].get("strideClip"),
                "run" if pose == "run" else None,
            )
            if pose == "ride":
                self.assertEqual(player["Animator"]["sheet"], "../sprites/mare.json")
                self.assertEqual(actor.read(out / "sprites/mare.json"), actor.mare())
                self.assertEqual(
                    (out / "sprites/mare.png").read_bytes(),
                    (self.pack / "mare.png").read_bytes(),
                )
                self.assertEqual(player["Saddle"]["rider"], "../sprites/mounted.json")
                self.assertEqual(
                    (out / "sprites/mounted.png").read_bytes(),
                    (self.pack / "mounted.png").read_bytes(),
                )
            else:
                self.assertEqual(player["Animator"]["sheet"], "../sprites/sedge.json")
                tags = actor.read(out / "sprites/sedge.json")["meta"]["frameTags"]
                self.assertEqual("repeat" in tags[1], pose == "run")
        self.assertEqual((actor.RIVER / "prefabs/Rider.json").read_bytes(), original)
        self.assertEqual(
            (self.pack / "sedge.json").read_bytes(),
            (SOURCE / "export/sedge.json").read_bytes(),
        )

    def test_mirrored_horse_keeps_the_rider_anchor(self):
        mare = actor.mare()
        pivot, socket = mare["meta"]["slices"]
        self.assertEqual(pivot["keys"][-1]["bounds"]["x"], 21)
        for west, east in ((5, 0), (6, 1), (7, 4)):
            for row in range(8):
                left = socket["keys"][west * 8 + row]["bounds"]
                right = socket["keys"][east * 8 + row]["bounds"]
                self.assertEqual(left["x"] - 21, 20 - right["x"])
                self.assertEqual(left["y"], right["y"])
            for index in range(4):
                tag = mare["meta"]["frameTags"][west * 4 + index]
                self.assertTrue(tag["name"].endswith("_" + actor.DIRECTIONS[west]))
                self.assertEqual(tag["from"] // 8, west)
                self.assertEqual(tag["to"] // 8, west)

    def test_bad_inputs_never_overwrite_an_artist_project(self):
        with self.assertRaises(FileExistsError):
            actor.stage(self.pack, self.root, "ride")
        with self.assertRaises(ValueError):
            actor.stage(self.pack, actor.RIVER / "nested", "run")
        with self.assertRaises(ValueError):
            actor.stage(self.pack, self.root / "jump", "jump")
        (self.pack / "shield.png").unlink()
        with self.assertRaises(FileNotFoundError):
            actor.stage(self.pack, self.root / "incomplete", "run")
        self.assertFalse((self.root / "incomplete").exists())

    def test_invalid_export_metadata(self):
        cases = [
            (
                "mare",
                lambda doc: doc["meta"]["slices"][1]["keys"][-1]["bounds"].update(x=0),
            ),
            ("sedge", lambda doc: doc["frames"].pop()),
            ("sedge", lambda doc: doc["meta"]["layers"].reverse()),
            ("sedge", lambda doc: doc["meta"]["frameTags"].pop()),
            (
                "sedge",
                lambda doc: doc["meta"]["frameTags"][1].update(data="1:hitbox:on"),
            ),
            ("mounted", lambda doc: doc["frames"].reverse()),
            ("mounted", lambda doc: doc["frames"][0].update(duration=20)),
            (
                "mounted",
                lambda doc: doc["meta"]["slices"][0]["keys"][0]["bounds"].update(y=9),
            ),
            ("mounted", lambda doc: doc["meta"]["slices"][1].update(data="weapon")),
            (
                "mounted",
                lambda doc: doc["meta"]["slices"].append(doc["meta"]["slices"][1]),
            ),
        ]
        for i, (name, change) in enumerate(cases):
            with self.subTest(case=i):
                path = self.pack / (name + ".json")
                doc = actor.read(SOURCE / "export" / path.name)
                change(doc)
                actor.write(path, doc)
                with self.assertRaises(ValueError):
                    actor.validate(self.pack)
                shutil.copyfile(SOURCE / "export" / path.name, path)
        path = self.pack / "cloak.png"
        path.write_bytes(path.read_bytes()[:24])
        with self.assertRaises(ValueError):
            actor.validate(self.pack)

    def test_export_and_reorder(self):
        def simulate(args, cwd, check, stdout):
            if args[0] == "cook":
                for ext in (".png", ".json"):
                    shutil.copyfile(self.pack / ("sedge" + ext), cwd / ("sedge" + ext))
                return
            if "--script" in args:
                shutil.copyfile(self.pack / "mare.png", cwd / "mare.png")
                return
            name = args[args.index("--sheet") + 1]
            shutil.copyfile(self.pack / name, cwd / name)
            if name == "mounted.png":
                data = actor.read(self.pack / "mounted.json")
                data["frames"].sort(
                    key=lambda row: (row["frame"]["y"], row["frame"]["x"])
                )
                actor.write(cwd / "mounted.json", data)

        target = self.root / "new art"
        with patch("actor.subprocess.run", side_effect=simulate):
            actor.export(SOURCE, target, "cook", "aseprite")
            with self.assertRaises(FileExistsError):
                actor.export(SOURCE, target, "cook", "aseprite")
        for path in self.pack.iterdir():
            self.assertEqual(path.read_bytes(), (target / path.name).read_bytes())
        with patch("actor.subprocess.run", side_effect=OSError("export interrupted")):
            with self.assertRaises(OSError):
                actor.export(SOURCE, self.root / "failed", "cook", "aseprite")
        self.assertFalse((self.root / "failed").exists())


if __name__ == "__main__":
    unittest.main()
