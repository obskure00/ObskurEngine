"""Check the production brief against the exported prototype and its sound bank."""
from pathlib import Path
import unittest
import wave

ROOT = Path(__file__).resolve().parents[2]
ART = ROOT / 'art/chapel'
GAME = ROOT / 'games/chapel'


class ChapelAssets(unittest.TestCase):
    def test_prototype_sources(self):
        # Relative paths are identical in the source project and the prototype.
        sources = {
            'courtyard': ['maps/cliffs.png', 'maps/tops.png', 'maps/heights.png',
                          'sprites/chapel.png', 'sprites/lantern.png', 'sprites/heather.png',
                          'sprites/stone.png', 'sprites/tracery.png', 'sprites/tree.png',
                          'sprites/tree@emissive.png', 'sprites/ember.json'],
            'belfry': ['sprites/sedge.png', 'sprites/sedge.json', 'sprites/warden.png'],
            'sample': ['sprites/player.png'],
        }
        expected = set()
        for project, files in sources.items():
            for file in files:
                with self.subTest(file=file):
                    expected.add(GAME / file)
                    self.assertEqual((GAME / file).read_bytes(),
                                     (ROOT / 'games' / project / file).read_bytes(), file)
        self.assertEqual(set(GAME.rglob('*.png')) | set((GAME / 'sprites').glob('*.json')),
                         expected)

    def test_sound_bank(self):
        for name, ms in [('sweep', 180), ('bow', 220), ('pulse', 320),
                         ('impact', 150), ('hurt', 230), ('ring', 240)]:
            with self.subTest(cue=name):
                with wave.open(str(ROOT / 'assets/combat' / (name + '.wav')), 'rb') as cue:
                    self.assertEqual((cue.getnchannels(), cue.getsampwidth(), cue.getframerate()),
                                     (1, 2, 24000))
                    frames = cue.readframes(cue.getnframes())
                    self.assertEqual(len(frames), ms * 24 * 2)
                    self.assertTrue(any(frames))


if __name__ == '__main__':
    unittest.main()
