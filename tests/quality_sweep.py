"""Exercise the M17.4 capture command and verify comparable samples across presets."""

import argparse
import json
import math
from pathlib import Path
import statistics
import subprocess
import tempfile


def verify(report, preset, width):
    def require(condition, detail):
        if not condition:
            raise ValueError(f"{preset} {width}: {detail}")

    require(report["preset"] == preset, "incorrect preset")
    require(report["viewport"] == [width, width * 9 // 16], "incorrect viewport")
    require(report["worldTarget"] == [960, 540], "art target changed")
    require(min(report["drawablePixels"]) > 0, "empty output")
    require(report["warmup"] == 16 and report["frames"] == 120, "incomplete sweep")
    require(report["timerBits"] > 0, "missing timer")
    require(report["peakResidentTextureBytes"] is None, "unexpected residency claim")
    path = report["cameraOrigins"]
    require(len(path) == 120 and path[0] != path[-1], "missing camera movement")
    timings = report["timings"]
    required = {"heightfield", "shadows", "atmosphere", "bloom", "ui", "output", "total"}
    require(required <= timings.keys(), "missing pass")
    for name, values in timings.items():
        samples = values["samplesMs"]
        require(len(samples) == 120, f"incomplete {name} samples")
        require(all(math.isfinite(x) and x >= 0 for x in samples), f"invalid {name}")
        require(values["medianMs"] == statistics.median(samples), f"{name} median")
        require(values["p95Ms"] == sorted(samples)[113], f"{name} P95")
    for i, total in enumerate(timings["total"]["samplesMs"]):
        parts = sum(v["samplesMs"][i] for k, v in timings.items() if k != "total")
        require(math.isclose(total, parts, abs_tol=1e-10), "inconsistent total")
    require(timings["total"]["medianMs"] > 0, "empty measurements")
    return (report["renderer"], report["vendor"], report["gl"], path, report["stateHash"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("destination", type=Path, help="New report directory")
    args = parser.parse_args()
    exe = args.executable.resolve(strict=True)
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "existing.json"
        path.write_text("preserve")
        invalid = Path(tmp) / "invalid.json"
        for options in ([], ["bad", "640", invalid], ["low", "0", invalid], ["full", "240", path]):
            if subprocess.run([exe, *options]).returncode != 1:
                raise RuntimeError(f"Expected argument rejection for {options}")
        if path.read_text() != "preserve" or invalid.exists():
            raise RuntimeError("Invalid command changed an output")
    args.destination.mkdir()
    reference = None
    for width in (240, 640, 1280):
        for preset in ("full", "balanced", "low"):
            target = args.destination / f"{preset}-{width}.json"
            subprocess.run([exe, preset, str(width), target], check=True)
            report = json.loads(target.read_text(encoding="utf-8"))
            current = verify(report, preset, width)
            if reference is not None and current != reference:
                raise ValueError(f"{target}: renderer, camera path or simulation changed")
            reference = current
            print(f"Verified {target} on {report['renderer']}", flush=True)


if __name__ == "__main__":
    main()
