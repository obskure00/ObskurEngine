"""Check the production brief against the two projects and its sound bank."""

import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
import wave

import painterly

ROOT = Path(__file__).resolve().parents[2]
GAME = ROOT / "games/chapel"


class ChapelAssets(unittest.TestCase):
    def test_classic_sources(self):
        sources = {
            "courtyard": [
                "maps/heights.png",
                "sprites/lantern.png",
                "sprites/tracery.png",
            ],
            "belfry": ["sprites/sedge.png", "sprites/sedge.json", "sprites/warden.png"],
        }
        generated = (
            "aisle arcade ash bell chapel heather merchant oath rider runner scribe stone "
            "tree tree@emissive vestry"
        ).split()
        expected = {GAME / "sprites" / (name + ".png") for name in generated}
        expected.update(
            GAME / "maps" / (name + ".png") for name in ["tops", "bank", "cliffs"]
        )
        expected.add(GAME / "sprites/ember.json")
        for project, files in sources.items():
            for file in files:
                with self.subTest(file=file):
                    expected.add(GAME / file)
                    self.assertEqual(
                        (GAME / file).read_bytes(),
                        (ROOT / "games" / project / file).read_bytes(),
                        file,
                    )
        self.assertEqual(
            set(GAME.rglob("*.png")) | set((GAME / "sprites").glob("*.json")), expected
        )

    def test_chapel_corner_matches_collision(self):
        orchard = json.loads((GAME / "maps/orchard.tmj").read_text(encoding="utf8"))
        layers = {layer["name"]: layer for layer in orchard["layers"]}
        objects = layers["Entities"]["objects"]
        (wall,) = layers["Collision"]["objects"]
        for name, kind in [("Chapel", "SouthFace"), ("Vestry", "EastFace")]:
            (face,) = [item for item in objects if item["type"] == name]
            self.assertEqual(
                (face["x"], face["y"]),
                (wall["x"] + wall["width"], wall["y"] + wall["height"]),
            )
            self.assertIn(
                {"name": "revealCorner", "type": "bool", "value": True},
                face["properties"],
            )
            path = GAME / "prefabs" / (name + ".json")
            sprite = json.loads(path.read_text(encoding="utf8"))["components"]["Sprite"]
            self.assertEqual(sprite["kind"], kind)
            self.assertTrue(sprite["reveal"])

    @unittest.skipUnless(
        importlib.util.find_spec("PIL"), "optional Pillow export tools"
    )
    def test_classic_export(self):
        import classic
        from PIL import Image

        classic.check()
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaises(FileExistsError):
                classic.export(Path(directory))
        # All top and transition variants own the same half-open diamond.
        with Image.open(GAME / "maps/tops.png") as tops, Image.open(
            GAME / "maps/bank.png"
        ) as bank:
            mask = tops.crop((0, 0, 32, 16)).getchannel("A").tobytes()
            self.assertEqual(mask.count(255), 256)
            for sheet, count in [(tops, 8), (bank, 50)]:
                for index in range(count):
                    x = index * 32 % sheet.width
                    y = index * 32 // sheet.width * 16
                    self.assertEqual(
                        sheet.crop((x, y, x + 32, y + 16)).getchannel("A").tobytes(),
                        mask,
                    )

    def test_painterly_shares_playable_sources(self):
        with tempfile.TemporaryDirectory() as directory:
            dest = Path(directory) / "review"
            painterly.stage(dest)
            with self.assertRaises(FileExistsError):
                painterly.stage(dest)
            for source in (GAME, painterly.ART):
                with self.assertRaises(ValueError):
                    painterly.stage(source / "nested")
            shared = (
                "maps/*.tmj",
                "scripts/*.lua",
                "data/**/*.json",
                "*.ink",
                "*.ink.json",
            )
            for pattern in shared:
                files = {f.relative_to(GAME) for f in GAME.glob(pattern)}
                self.assertTrue(files)
                self.assertEqual(
                    files, {f.relative_to(dest) for f in dest.glob(pattern)}
                )
                for path in files:
                    self.assertEqual(
                        (GAME / path).read_bytes(), (dest / path).read_bytes(), path
                    )
            # Regenerate presentation-only changes from the current Classic prefabs.
            # This catches stale scripts, NPC references and collision on either side.
            meta = Path(directory) / "metadata"
            for name in ("maps", "sprites", "prefabs"):
                (meta / name).mkdir(parents=True)
            painterly.metadata(meta)
            expected = {p.relative_to(meta) for p in meta.rglob("*") if p.is_file()}
            actual = {
                p.relative_to(painterly.ART)
                for p in painterly.ART.rglob("*")
                if p.is_file() and p.suffix != ".png"
            }
            self.assertEqual(
                actual, expected | {Path("hud.json"), Path("ui/theme.json")}
            )
            for path in expected:
                self.assertEqual(
                    painterly.read(meta / path), painterly.read(dest / path), path
                )
            manifest = painterly.read(dest / "game.json")
            self.assertEqual(manifest["resolution"], [640, 360])
            self.assertEqual(manifest["artPixelsPerUnit"], 4)
            self.assertEqual(manifest["worldViewWidth"], 240)
            for name in ("Sedge", "Warden", "Rill", "EmberTree", "Ash"):
                path = Path("prefabs") / (name + ".json")
                for key, value in painterly.read(GAME / path)["components"].items():
                    if key != "Sprite":
                        self.assertEqual(
                            painterly.read(dest / path)["components"][key], value
                        )

    @unittest.skipUnless(
        importlib.util.find_spec("PIL"), "optional Pillow export tools"
    )
    def test_painterly_export(self):
        painterly.check()
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaises(FileExistsError):
                painterly.export(Path(directory))

    def test_sound_bank(self):
        for name, ms in [
            ("sweep", 180),
            ("bow", 220),
            ("pulse", 320),
            ("impact", 150),
            ("hurt", 230),
            ("ring", 240),
        ]:
            with self.subTest(cue=name):
                with wave.open(
                    str(ROOT / "assets/combat" / (name + ".wav")), "rb"
                ) as cue:
                    self.assertEqual(
                        (cue.getnchannels(), cue.getsampwidth(), cue.getframerate()),
                        (1, 2, 24000),
                    )
                    frames = cue.readframes(cue.getnframes())
                    self.assertEqual(len(frames), ms * 24 * 2)
                    self.assertTrue(any(frames))


if __name__ == "__main__":
    unittest.main()
