"""Exercise the development player's replay exit status with isolated preferences."""
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory


def main(player):
    root = Path(__file__).resolve().parents[1]
    recording = root / "tests/fixtures/playtest/hollow_bell.json"
    replay = json.loads(recording.read_text(encoding="utf-8"))
    steps = replay["input"]["steps"]

    def run(success, message, *args):
        with TemporaryDirectory() as prefs:
            result = subprocess.run(
                [player, "games/sample", "--hidden", "--mute", "--pref-path", prefs,
                 "--playtest-replay", *map(str, args)],
                cwd=root, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                encoding="utf-8", errors="replace", timeout=120, check=False)
        if (result.returncode == 0) != success or message not in result.stdout:
            raise AssertionError(f"{args} returned {result.returncode}\n{result.stdout}")
        if not success and "Playtest matched" in result.stdout:
            raise AssertionError(result.stdout)

    if sys.argv[2:] == ["--no-editor"]:
        run(False, "requires a development build", recording, "--steps", steps)
        return
    run(False, "usage:")
    run(False, "usage:", "")
    run(False, "usage:", recording, "--playtest-replay", recording)
    run(True, f"Playtest matched {len(replay['hashes'])} hashes", recording, "--steps", steps)
    run(False, "Playtest incomplete", recording, "--steps", steps - 1)
    run(False, "Playtest incomplete", recording, "--frames", 1)
    with TemporaryDirectory() as folder:
        changed = Path(folder) / "changed.json"
        run(False, "Invalid playtest recording", changed, "--steps", steps)
        short = json.loads(recording.read_text(encoding="utf-8"))
        first = short["input"]["frames"][0]
        short["input"].update(steps=1, frames=[dict(first, n=1)])
        short["hashes"] = []
        changed.write_text(json.dumps(short), encoding="utf-8")
        run(False, "Invalid playtest recording", changed, "--steps", 1)
        replay["hashes"][-1][1] ^= 1
        changed.write_text(json.dumps(replay), encoding="utf-8")
        run(False, f"Playtest diverged at step {steps}", changed, "--steps", steps)
        # Real-time mode must exit on divergence without a frame cap.
        replay["hashes"].insert(0, [1, 0])
        changed.write_text(json.dumps(replay), encoding="utf-8")
        run(False, "Playtest diverged at step 1", changed)


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())
