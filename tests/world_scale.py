"""Generate the M25.1 route and compare finite maps, preloading and a single-chunk window."""

import argparse
from copy import deepcopy
import json
import math
from pathlib import Path
import platform
import shutil
import statistics
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
POLICIES = ("warp", "preload", "window")


def route(window):
    return [(f"{area}{i}", 1 if window or area == "inn" else 4)
            for area in ("wood", "ridge", "inn", "bank")
            for i in range(4 if window and area != "inn" else 1)]


def project(root, window):
    shutil.copytree(ROOT / "games/sample", root)
    for file in ("prefabs/Heather.json", "prefabs/Tree.json", "sprites/heather.png",
                 "sprites/tree.png"):
        shutil.copyfile(ROOT / "games/river" / file, root / file)
    manifest = root / "game.json"
    game = json.loads(manifest.read_text())
    game.pop("startScript")
    game.update(titleScreen=False, startMap="maps/wood0.tmj", startSpawn="section0")
    manifest.write_text(json.dumps(game))
    base = json.loads((root / "maps/town.tmj").read_text())
    maps = route(window)
    for index, (name, sections) in enumerate(maps):
        tiled = deepcopy(base)
        height, entities = tiled["layers"]
        tiled["width"] = height["width"] = sections * 32
        tiled["height"] = height["height"] = 32
        height["data"] = [1] * (1024 * sections)
        indoor = name == "inn0"
        tiled["properties"].append(dict(name="indoor", type="bool", value=indoor))
        spawn, *_, warp = entities["objects"]
        objects = entities["objects"] = []
        for section in range(sections):
            x = section * 512
            objects.append(dict(spawn, name=f"section{section}", x=x + 256, y=256))
            if indoor:
                continue
            # One plant per 4x4 cells, with an enemy in each quadrant.
            for row in range(8):
                for col in range(8):
                    kind = "Tree" if (col + row) % 4 == 0 else "Heather"
                    objects.append(dict(spawn, type=kind, name=f"plant{len(objects)}",
                                        x=x + col * 64 + 32, y=row * 64 + 32))
            for dx in (128, 384):
                for y in (128, 384):
                    objects.append(dict(spawn, type="Slime", name=f"slime{len(objects)}",
                                        x=x + dx, y=y))
        following = maps[(index + 1) % len(maps)][0]
        warp.update(x=sections * 512 - 16, y=256)
        for prop in warp["properties"]:
            prop["value"] = dict(targetMap=following + ".tmj", targetSpawn="section0",
                                 transition="none")[prop["name"]]
        objects.append(warp)
        for i, obj in enumerate(objects, 1):
            obj["id"] = i
        tiled["nextobjectid"] = len(objects) + 1
        (root / "maps" / (name + ".tmj")).write_text(json.dumps(tiled))


def capture(exe, root, policy):
    mode = "preload" if policy == "preload" else "warp"
    result = subprocess.run([exe, root, mode], capture_output=True, text=True, timeout=180)
    reports = [line.removeprefix("WORLD_SCALE ") for line in result.stdout.splitlines()
               if line.startswith("WORLD_SCALE ")]
    if result.returncode or len(reports) != 1:
        raise RuntimeError(result.stdout[-1500:] + result.stderr[-1500:])
    return json.loads(reports[0])


def summarize(report, policy):
    maps = route(policy == "window")
    samples = report["samples"]
    if not report["renderer"] or report["baselineBytes"] <= 0 or len(samples) != len(maps) * 3:
        raise ValueError("incomplete capture")
    for i, item in enumerate(samples):
        name, sections = maps[(i + 1) % len(maps)]
        indoor = name == "inn0"
        if (item["map"] != f"maps/{name}.tmj" or item["indoor"] != indoor
                or item["enemies"] != (0 if indoor else sections * 4)
                or item["plants"] != (0 if indoor else sections * 64)
                or len(item["approachMs"]) != maps[i % len(maps)][1] * 4
                or (item["ready"] and policy != "preload")):
            raise ValueError(f"unexpected route or population at {i}: {item}")
        timings = [item["loadMs"], item["firstFrameMs"], *item["approachMs"]]
        if (not all(math.isfinite(t) and t > 0 for t in timings)
                or item["loadMs"] > item["firstFrameMs"]
                or min(item["residentBytes"], item["approachPeakBytes"]) <= 0):
            raise ValueError("invalid timing or memory")
    crossing = [s["firstFrameMs"] for s in samples]
    return dict(loadMedianMs=statistics.median(s["loadMs"] for s in samples),
                firstMedianMs=statistics.median(crossing), firstWorstMs=max(crossing),
                worstMs=max(max(crossing), max(max(s["approachMs"]) for s in samples)),
                crossingMsPerLap=sum(crossing) / 3,
                peakSampleBytes=max(max(s["residentBytes"], s["approachPeakBytes"])
                                    for s in samples),
                ready=sum(s["ready"] for s in samples), crossings=len(samples))


def check_statistics(reference):
    # The worst frame can be on approach. Include the overlap of two resident maps.
    known = deepcopy(reference)
    for i, sample in enumerate(known["samples"]):
        sample.update(loadMs=i + 1, firstFrameMs=i + 2, residentBytes=123,
                      approachPeakBytes=456, approachMs=[1] * len(sample["approachMs"]))
    known["samples"][2]["approachMs"][0] = 77
    expected = dict(loadMedianMs=6.5, firstMedianMs=7.5, firstWorstMs=13, worstMs=77,
                    crossingMsPerLap=30, peakSampleBytes=456, ready=0, crossings=12)
    if summarize(known, "warp") != expected:
        raise RuntimeError("incorrect summary")


def check_failures(exe, root, reference):
    def reject(*args):
        result = subprocess.run([exe, *args], capture_output=True, text=True, timeout=60)
        if result.returncode != 1 or "WORLD_SCALE " in result.stdout:
            raise RuntimeError(f"expected a clean rejection of {args}")

    reject(root, "bad-policy")
    reject(root / "absent", "warp")
    # The source map is still valid. Neither policy may report a failed crossing.
    (root / "maps/ridge0.tmj").unlink()
    reject(root, "warp")
    reject(root, "preload")
    for field, value in (("map", "wrong.tmj"), ("ready", True), ("indoor", True),
                         ("enemies", 0), ("plants", 0), ("approachMs", []),
                         ("loadMs", math.inf), ("firstFrameMs", 0),
                         ("approachPeakBytes", 0), ("residentBytes", 0)):
        broken = deepcopy(reference)
        broken["samples"][0][field] = value
        try:
            summarize(broken, "warp")
        except ValueError:
            continue
        raise RuntimeError(f"accepted invalid {field}")
    broken = deepcopy(reference)
    broken["samples"].pop()
    try:
        summarize(broken, "warp")
    except ValueError:
        return
    raise RuntimeError("accepted an incomplete lap")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("--test", action="store_true")
    args = parser.parse_args()
    reports = {}
    with tempfile.TemporaryDirectory() as tmp:
        whole, window = Path(tmp) / "whole", Path(tmp) / "window"
        project(whole, False)
        project(window, True)
        for policy in POLICIES:
            report = capture(args.executable.resolve(), window if policy == "window" else whole,
                             policy)
            report["summary"] = summarize(report, policy)
            reports[policy] = report
        if args.test:
            check_statistics(reports["warp"])
            check_failures(args.executable.resolve(), whole, reports["warp"])
    if len({(r["renderer"], r["gl"]) for r in reports.values()}) != 1:
        raise ValueError("renderer changed between runs")
    if args.test:
        return
    print(json.dumps(dict(system=platform.platform(), cpu=platform.processor(), policies=reports),
                     indent=2))


if __name__ == "__main__":
    main()
