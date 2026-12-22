"""Record and verify M28.1 Tracy captures. Use a new output directory."""
import argparse
import csv
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
EXT = ".exe" if os.name == "nt" else ""
ROUTES = {
    "classic": "Silent Chapel: carry the page to the crypt and return through the cloister",
    "painterly": "Silent Chapel: Painterly shares the route and both outcomes",
}
PASSES = {"gbuffer", "heightfield", "shadows", "lighting", "light sprites", "composite",
          "reflections", "translucent", "atmosphere", "bloom", "debug view", "resolve",
          "UI", "Output"}
PHASES = {"input", "ai", "gameplay", "physics", "postPhysics", "combat", "script",
          "animation", "camera", "fx", "audio", "ui"}


def summarize(cpu, gpu, plots, route, require_gpu):
    def add(target, name, count, duration):
        if duration < 0 or count < 1:
            raise ValueError(f"{route} invalid timing for {name}")
        entry = target.setdefault(name, {"count": 0, "total_ns": 0})
        entry["count"] += count
        entry["total_ns"] += duration

    zones = {}
    for row in cpu:
        # Some systems share the enclosing phase's name. Keep their timings separate.
        source = row["src_file"].replace("\\", "/").split("/")[-1]
        prefix = {"scene.cpp": "phase.", "scheduler.cpp": "system."}.get(source, "")
        add(zones, prefix + row["name"], int(row["counts"]), int(row["total_ns"]))
    passes = PASSES.copy()
    expected = {"Fixed update", "system.physics", "Swap buffers", "Asset read and decode",
                "Load map", "Frame arena heap allocation", "Wait for jobs", "Wait for assets"}
    if route == "endurance":
        expected.update({"Read save", "Write save", "Serialize campaign", "Restore campaign"})
    if route == "editor":
        passes.add("Editor")
        expected.add("Editor panels")
    else:
        expected |= {"Travel", "system.abilities"}
    if route in ROUTES:
        expected |= {"Read back world", "Read back UI", "Read back window"}
    expected.update("phase." + phase for phase in PHASES)
    missing = sorted((expected | passes) - zones.keys())
    if missing:
        raise ValueError(f"{route} missing CPU zones: {missing}")
    frames = zones["Swap buffers"]["count"]
    times = {}
    for name, _, _, duration in gpu:
        add(times, name, 1, int(duration))
    for name in sorted(passes):
        if zones[name]["count"] != frames or (
                (require_gpu or times) and times.get(name, {}).get("count") != frames):
            raise ValueError(f"{route} incomplete {name} coverage for {frames} frames")
    if route == "endurance" and zones["Travel"]["count"] != 120:
        raise ValueError("incomplete endurance trace")
    counters = {}
    for name in ("Frame arena heap allocations", "Frame arena bytes used", "Texture storage"):
        values = plots.get(name)
        if not values:
            raise ValueError(f"{route} missing {name}")
        counters[name] = {"peak": max(values), "last": values[-1]}
    if counters["Texture storage"]["peak"] <= 0 or counters["Texture storage"]["last"] != 0:
        raise ValueError(f"{route} incomplete texture allocation history")
    return {"frames": frames, "cpu": zones, "gpu": times, "plots": counters}


def verify(exporter, trace, require_gpu):
    # Tracy does not quote commas in source paths. Use a tab for the separator.
    def export(*options):
        return subprocess.check_output([exporter, "-s", "\t", *options, trace], text=True,
                                       encoding="utf-8", timeout=90).splitlines()

    cpu = csv.DictReader(export(), dialect="excel-tab")
    gpu = csv.reader(export("-g"), dialect="excel-tab")
    next(gpu, None)
    plots = {}
    values = export("-u", "-p", "-f", "__plots_only__")
    for row in csv.DictReader(values, dialect="excel-tab"):
        if row["value"]:
            plots.setdefault(row["name"], []).append(float(row["value"]))
    return summarize(cpu, gpu, plots, trace.stem, require_gpu)


def record(capture, trace, command):
    # Isolate this client from other Tracy applications on the default port.
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = str(sock.getsockname()[1])
    env = dict(os.environ, OBSKUR_TRACY_WAIT_MS="15000", TRACY_PORT=port)
    with trace.with_suffix(".log").open("wb") as log:
        process = subprocess.Popen([capture, "-a", "127.0.0.1", "-p", port, "-o", trace],
                                   stdout=log, stderr=subprocess.STDOUT)
        try:
            subprocess.run(command, cwd=ROOT, env=env, stdout=log, stderr=subprocess.STDOUT,
                           check=True, timeout=360)
            if process.wait(timeout=45) or not trace.is_file():
                raise RuntimeError(f"No valid recording for {trace}")
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bin", type=Path, help="Instrumented engine binaries")
    parser.add_argument("tools", type=Path, help="Directory with tracy-capture and tracy-csvexport")
    parser.add_argument("output", type=Path, help="New directory for traces, logs and summary")
    parser.add_argument("--smoke", action="store_true", help="Only record the short editor check")
    parser.add_argument("--cpu-only", action="store_true", help="Allow missing GPU timestamps")
    args = parser.parse_args()
    binaries = args.bin.resolve()
    tools = args.tools.resolve()
    output = args.output.resolve()
    output.mkdir(parents=True)
    with tempfile.TemporaryDirectory() as tmp:
        jobs = {"editor": [binaries / ("obskur_player" + EXT), "games/river",
                           "--engine-assets", "assets", "--pref-path", tmp,
                           "--hidden", "--mute", "--overlay", "--steps", "12"]}
        if not args.smoke:
            jobs["endurance"] = [sys.executable, "-B", ROOT / "tests/travel_endurance.py",
                                 binaries / ("obskur_travel_endurance" + EXT),
                                 "--output", output / "travel.json"]
            for name, case in ROUTES.items():
                jobs[name] = [binaries / ("obskur_render_tests" + EXT), "-tc=" + case]
        reports = {}
        for name, command in jobs.items():
            trace = output / (name + ".tracy")
            print(f"Recording {name} (see {trace.with_suffix('.log')})", flush=True)
            record(tools / ("tracy-capture" + EXT), trace, command)
            report = verify(tools / ("tracy-csvexport" + EXT), trace, not args.cpu_only)
            print(f"{name}: {report['frames']} frames, {len(report['gpu'])} GPU zones by name")
            reports[name] = report
        (output / "summary.json").write_text(json.dumps(reports, indent=2, sort_keys=True) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
