"""Repository and project-template checks. Run with Python 3 and PyYAML."""

import unittest
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[1]
WORKFLOW = Path(".github/workflows/ci.yml")


class WorkflowTest(unittest.TestCase):
    def check_build(self, root, checkout_paths):
        # BaseLoader leaves "on" and "false" as strings, without YAML 1.1 conversions.
        workflow = yaml.load(
            (root / WORKFLOW).read_text(encoding="utf-8"), Loader=yaml.BaseLoader
        )
        self.assertIn("pull_request", workflow["on"])
        self.assertEqual(workflow.get("permissions"), {"contents": "read"})
        paths = []
        for name, job in workflow["jobs"].items():
            with self.subTest(job=name):
                self.assertNotIn("permissions", job)
                for step in job["steps"]:
                    if "uses" not in step:
                        continue
                    action, _, revision = step["uses"].partition("@")
                    self.assertRegex(revision, r"^[0-9a-f]{40}$", action)
                    if action == "actions/checkout":
                        options = step.get("with", {})
                        self.assertEqual(options.get("persist-credentials"), "false")
                        paths.append(options.get("path", "."))
        self.assertCountEqual(paths, checkout_paths)

    def test_engine(self):
        self.check_build(ROOT, ["."] * 4)

    def test_template(self):
        self.check_build(ROOT / "templates/project", ["game", "engine"])


if __name__ == "__main__":
    unittest.main()
