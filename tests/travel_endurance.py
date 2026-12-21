"""Exercise checkpoint recovery and map ownership over 100 measured crossings."""

import argparse
from copy import deepcopy
import json
import math
from pathlib import Path
import shutil
import statistics
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
MIB = 1024 * 1024
COUNTERS = {"maps", "entities", "bodies", "party", "assets", "references", "assetListeners",
            "worldListeners", "systems", "textures", "textureBytes"}


def make_project(root):
    shutil.copytree(ROOT / "games/sample", root)
    path = root / "game.json"
    game = json.loads(path.read_text())
    game.pop("startScript")
    game["titleScreen"] = False
    path.write_text(json.dumps(game))
    (root / "prefabs/Gate.json").write_text('{"components":{"Door":{}}}')
    (root / "data/quests/route.json").write_text(
        '{"route":{"stages":"return","rewards":"flag route.won"}}')
    (root / "data/quest_stages/route.json").write_text('{"route.return":{}}')
    base = json.loads((root / "maps/town.tmj").read_text())
    for area, destination in (("town", "inn"), ("inn", "town")):
        tiled = deepcopy(base)
        tiled["properties"].append(dict(name="indoor", type="bool", value=area == "inn"))
        entities = tiled["layers"][1]
        spawn, *_, warp = entities["objects"]
        for prop in warp["properties"]:
            if prop["name"] == "targetMap":
                prop["value"] = destination + ".tmj"
        entities["objects"] = [spawn, warp]
        if area == "town":
            entities["objects"].extend([
                dict(spawn, id=2, name="loot", type="Chest", x=48),
                dict(spawn, id=3, name="gate", type="Gate", x=64)])
        (root / "maps" / (area + ".tmj")).write_text(json.dumps(tiled))


def summarize(report):
    baseline, samples = report["baseline"], report["samples"]
    if len(baseline) != 10 or len(samples) != 100 or type(report["sanitizers"]) is not bool:
        raise ValueError("incomplete capture")
    for i, row in enumerate(baseline + samples):
        phase = i % 10
        indoor = phase % 2 == 0
        resources = row["resources"]
        expected = "maps/inn.tmj" if indoor else "maps/town.tmj"
        if (row["phase"] != phase or row["map"] != expected or row["opened"] != 1
                or row["deaths"] != 1 + (i + 6) // 10 or row["rain"] != (0 if indoor else 0.5)):
            raise ValueError(f"wrong route or game state at crossing {i}")
        party = 2 if phase < 5 else 1
        if (set(resources) != COUNTERS or resources["maps"] != 1 or resources["party"] != party
                or resources["entities"] != party + (0 if indoor else 2)
                or any(type(value) is not int or value < 1 for value in resources.values())):
            raise ValueError(f"invalid counters at crossing {i}: {resources}")
        reference = baseline[phase]["resources"]
        if resources != reference:
            diff = {k: (reference[k], v) for k, v in resources.items() if reference[k] != v}
            raise ValueError(f"resource change at crossing {i}: {diff}")
        for key in ("loadMs", "arrivalMs", "residentBytes"):
            if not math.isfinite(row[key]) or row[key] <= 0:
                raise ValueError(f"invalid {key} at crossing {i}")

    warm = max(row["residentBytes"] for row in baseline)
    peak = max(row["residentBytes"] for row in samples)
    # ASan retains freed blocks in its quarantine. Keep the exact ownership gates in both runs.
    allowance = (384 if report["sanitizers"] else 64) * MIB
    if peak > warm + allowance:
        raise ValueError(f"peak RSS {peak} exceeds warmed peak {warm} + {allowance}")
    result = dict(warmPeakBytes=warm, peakBytes=peak, allowanceBytes=allowance,
                  crossings=len(samples), recoveries=samples[-1]["deaths"] - baseline[-1]["deaths"])
    for mode, start in (("prepared", 0), ("warp", 1)):
        rows = samples[start::2]
        result[mode] = dict(medianLoadMs=statistics.median(row["loadMs"] for row in rows),
                            medianArrivalMs=statistics.median(row["arrivalMs"] for row in rows),
                            worstArrivalMs=max(row["arrivalMs"] for row in rows))
    return result


def negative_tests(report):
    def reject(broken):
        try:
            summarize(broken)
        except ValueError:
            return
        raise RuntimeError("accepted a broken endurance report")

    for sanitized, limit in ((False, 64), (True, 384)):
        boundary = deepcopy(report)
        boundary["sanitizers"] = sanitized
        warm = max(row["residentBytes"] for row in boundary["baseline"])
        for row in boundary["samples"]:
            row["residentBytes"] = warm + limit * MIB
        summarize(boundary)
        boundary["samples"][-1]["residentBytes"] += 1
        reject(boundary)
    for counter in COUNTERS:
        broken = deepcopy(report)
        broken["samples"][-1]["resources"][counter] += 1
        reject(broken)
    for field, value in (("phase", 0), ("opened", 2), ("deaths", 0), ("rain", 0),
                         ("map", "other"), ("loadMs", math.nan), ("arrivalMs", 0),
                         ("residentBytes", 0), ("residentBytes", 2**50)):
        broken = deepcopy(report)
        broken["samples"][-1][field] = value
        reject(broken)
    for key in ("samples", "baseline"):
        broken = deepcopy(report)
        broken[key].pop()
        reject(broken)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--test", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder) / "game"
        prefs = Path(folder) / "prefs"
        make_project(root)
        cmd = [args.executable.resolve(), root, prefs]
        result = subprocess.run(cmd, capture_output=True, text=True, timeout=180)
        reports = [line.removeprefix("TRAVEL_ENDURANCE ") for line in result.stdout.splitlines()
                   if line.startswith("TRAVEL_ENDURANCE ")]
        if result.returncode or len(reports) != 1:
            raise RuntimeError(result.stdout[-900:] + result.stderr[-1800:])
        report = json.loads(reports[0])
        report["summary"] = summarize(report)
        if args.test:
            negative_tests(report)
            (root / "maps/inn.tmj").unlink()
            failed = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
            if failed.returncode != 1 or "TRAVEL_ENDURANCE " in failed.stdout:
                raise RuntimeError("missing destination produced an invalid result")
        if args.output:
            args.output.write_text(json.dumps(report, indent=2) + "\n")
        print(json.dumps(report["summary"], indent=2))


if __name__ == "__main__":
    main()
