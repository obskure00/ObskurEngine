"""Tracy startup policy and capture regression tests, no external profiler required."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from profile_capture import PASSES, PHASES, ROOT, record, summarize


class CaptureTest(unittest.TestCase):
    def setUp(self):
        def zone(name, source="engine.cpp"):
            return {"name": name, "src_file": source, "counts": 1, "total_ns": 43}

        self.cpu = [zone(name) for name in PASSES | {
            "Fixed update", "Swap buffers", "Asset read and decode", "Wait for assets",
            "Wait for jobs", "Load map", "Frame arena heap allocation", "Travel",
            "Read back world", "Read back UI", "Read back window", "Read save",
            "Write save", "Serialize campaign", "Restore campaign"}]
        self.cpu += [zone(name, "sim/scene.cpp") for name in PHASES]
        self.cpu += [zone(name, r"sim\scheduler.cpp") for name in ("physics", "abilities")]
        self.gpu = [[name, "source", 0, 100] for name in PASSES]
        self.plots = {"Frame arena heap allocations": [1], "Frame arena bytes used": [2048],
                      "Texture storage": [0, 512, 0]}

    def test_require_complete_capture(self):
        result = summarize(self.cpu, self.gpu, self.plots, "classic", True)
        self.assertEqual(result["frames"], 1)
        self.assertEqual(result["gpu"]["UI"], {"count": 1, "total_ns": 100})
        self.assertEqual(result["cpu"]["system.physics"]["count"], 1)
        self.assertEqual(result["cpu"]["phase.physics"]["total_ns"], 43)
        self.assertEqual(result["plots"]["Texture storage"]["peak"], 512)
        for cpu, gpu, plots, route in [
                ([], self.gpu, self.plots, "classic"),
                (self.cpu, self.gpu[:-1], self.plots, "classic"),
                (self.cpu, self.gpu * 2, self.plots, "classic"),
                (self.cpu, self.gpu, {}, "classic"),
                (self.cpu, self.gpu, {**self.plots, "Texture storage": [0, 512]}, "classic"),
                (self.cpu, self.gpu, {**self.plots, "Texture storage": [0]}, "classic"),
                (self.cpu[:-2], self.gpu, self.plots, "classic"),
                (self.cpu, self.gpu, self.plots, "endurance"),
                (self.cpu, self.gpu, self.plots, "editor")]:
            with self.assertRaises(ValueError):
                summarize(cpu, gpu, plots, route, True)
        self.gpu[0][-1] = -1
        with self.assertRaisesRegex(ValueError, "invalid timing"):
            summarize(self.cpu, self.gpu, self.plots, "classic", True)

    def test_recorder_cleanup(self):
        with tempfile.TemporaryDirectory() as output, patch("subprocess.Popen") as popen:
            trace = Path(output) / "missing.tracy"
            recorder = popen.return_value
            recorder.poll.return_value = None
            with patch("subprocess.run", side_effect=subprocess.TimeoutExpired("game", 360)):
                with self.assertRaises(subprocess.TimeoutExpired):
                    record("capture", trace, ["game"])
            recorder.kill.assert_called_once()
            recorder.wait.assert_called_once()
            recorder.poll.return_value = recorder.wait.return_value = 0
            with patch("subprocess.run"), self.assertRaisesRegex(RuntimeError, "No valid"):
                record("capture", trace, ["game"])

    def test_cpu_only_requires_explicit_choice(self):
        with self.assertRaisesRegex(ValueError, "incomplete"):
            summarize(self.cpu, [], self.plots, "classic", True)
        with self.assertRaisesRegex(ValueError, "incomplete"):
            summarize(self.cpu, self.gpu[:-1], self.plots, "classic", False)
        result = summarize(self.cpu, [], self.plots, "classic", False)
        self.assertEqual(result["gpu"], {})


def startup(player, enabled, prefs):
    def check(wait, error=None):
        result = subprocess.run(
            [player, "games/chapel", "--engine-assets", "assets", "--hidden", "--mute",
             "--pref-path", prefs, "--steps", "2"], cwd=ROOT, timeout=30, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, text=True, errors="replace",
            env=dict(os.environ, OBSKUR_TRACY_WAIT_MS=wait))
        if error is None:
            if result.returncode or "[obskur:error]" in result.stdout:
                raise AssertionError(result.stdout)
        elif result.returncode <= 0 or error not in result.stdout:
            raise AssertionError(f"wait={wait}: {result.returncode} {result.stdout}")

    check("0")
    if enabled:
        for bad in ("-1", "3ms", "30001", "9999999999999999999"):
            check(bad, "OBSKUR_TRACY_WAIT_MS must be between")
        check("1", "Timed out waiting for a local Tracy connection")
    else:
        check("invalid")


if __name__ == "__main__":
    if len(sys.argv) == 3:
        with tempfile.TemporaryDirectory() as prefs:
            startup(Path(sys.argv[1]).resolve(), sys.argv[2] == "1", prefs)
    unittest.main(argv=[sys.argv[0]])
