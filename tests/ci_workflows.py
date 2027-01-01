"""Repository and project-template checks. Run with Python 3 and PyYAML."""

import unittest
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[1]
WORKFLOW = Path(".github/workflows/ci.yml")


class WorkflowTest(unittest.TestCase):
    def check_build(self, root, checkout_paths, uploads):
        # BaseLoader leaves "on" and "false" as strings, without YAML 1.1 conversions.
        workflow = yaml.load(
            (root / WORKFLOW).read_text(encoding="utf-8"), Loader=yaml.BaseLoader
        )
        self.assertIn("pull_request", workflow["on"])
        self.assertEqual(workflow.get("permissions"), {"contents": "read"})
        self.assertNotIn("pull_request_target", workflow["on"])
        self.assertNotIn("workflow_run", workflow["on"])
        paths = []
        artifacts = []
        pins = {}
        for name, job in workflow["jobs"].items():
            with self.subTest(job=name):
                self.assertNotIn("permissions", job)
                for step in job["steps"]:
                    if "uses" not in step:
                        continue
                    action, _, revision = step["uses"].partition("@")
                    self.assertRegex(revision, r"^[0-9a-f]{40}$", action)
                    self.assertEqual(pins.setdefault(action, revision), revision, action)
                    options = step.get("with", {})
                    if action == "actions/checkout":
                        self.assertEqual(options.get("allow-unsafe-pr-checkout"), "false")
                        self.assertEqual(options.get("persist-credentials"), "false")
                        paths.append(options.get("path", "."))
                    elif action == "actions/upload-artifact":
                        self.assertEqual(options.get("include-hidden-files"), "false")
                        self.assertEqual(options.get("archive"), "true")
                        self.assertEqual(options.get("if-no-files-found"), "ignore")
                        artifacts.append((name, step.get("if"), options.get("path")))
        self.assertCountEqual(paths, checkout_paths)
        self.assertCountEqual(artifacts, uploads)
        return pins

    def test_engine(self):
        self.check_build(
            ROOT,
            ["."] * 4,
            [
                (
                    "build",
                    "failure() && runner.os == 'Linux'",
                    "build/${{ matrix.preset }}/render_out/",
                ),
                ("asan", "failure()", "build/linux-clang-asan/render_out/"),
            ],
        )

    def test_engine_runners(self):
        workflow = yaml.load((ROOT / WORKFLOW).read_text(encoding="utf-8"), Loader=yaml.BaseLoader)
        self.assertEqual(set(workflow["on"]), {"push", "pull_request", "workflow_dispatch", "schedule"})
        self.assertEqual(workflow["on"]["push"]["branches"], ["main"])
        jobs = workflow["jobs"]
        self.assertEqual(jobs["build"]["runs-on"], "${{ matrix.os }}")
        matrix = jobs["build"]["strategy"]["matrix"]
        self.assertEqual(set(matrix), {"include"})
        self.assertIsInstance(matrix["include"], list)
        self.assertCountEqual(
            [(entry["os"], entry["preset"]) for entry in matrix["include"]],
            [
                ("ubuntu-24.04", "linux-gcc-release"),
                ("ubuntu-24.04", "linux-clang-release"),
                ("ubuntu-24.04", "linux-gcc-dev"),
                ("windows-2025", "windows-msvc-release"),
                ("windows-2025", "windows-msvc-dev"),
            ],
        )
        self.assertEqual(jobs["asan"]["runs-on"], "ubuntu-24.04")
        self.assertEqual(jobs["mingw"]["runs-on"], "windows-2025")
        self.assertEqual(jobs["format"]["runs-on"], "ubuntu-24.04")
        for name, job in jobs.items():
            if name != "build":
                self.assertIn(job["runs-on"], ("ubuntu-24.04", "windows-2025"), name)

    def test_template(self):
        pins = self.check_build(ROOT / "templates/project", ["game", "engine"], [])
        engine = yaml.load(
            (ROOT / WORKFLOW).read_text(encoding="utf-8"), Loader=yaml.BaseLoader
        )
        checkouts = {
            step["uses"]
            for job in engine["jobs"].values()
            for step in job["steps"]
            if step.get("uses", "").startswith("actions/checkout@")
        }
        self.assertEqual(checkouts, {"actions/checkout@" + pins["actions/checkout"]})


if __name__ == "__main__":
    unittest.main()
