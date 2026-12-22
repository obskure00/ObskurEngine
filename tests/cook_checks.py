"""Check same-name projects concurrently using POSIX stand-ins for authoring tools."""
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory


def check(cook):
    with TemporaryDirectory(prefix="cook checks ") as tmp:
        root = Path(tmp)
        scratch = root / "temp"
        scratch.mkdir()
        env = dict(os.environ, TMPDIR=str(scratch))
        compiler = root / "compile"
        # Neither compiler may return until both have written their own result.
        compiler.write_text("""#!/bin/sh
set -eu
cp "$3" "$2"
touch "$3.ready"
i=0
while [ "$i" -lt 200 ]; do
    if [ -f a/story.ink.ready ] && [ -f b/story.ink.ready ]; then
        exit 0
    fi
    i=$((i+1))
    sleep 0.05
done
exit 1
""", encoding="utf-8")
        compiler.chmod(0o700)

        def clean():
            if list(scratch.iterdir()):
                raise AssertionError(f"check left output behind: {list(scratch.iterdir())}")

        jobs = []
        for name in ("a", "b"):
            folder = root / name
            folder.mkdir()
            source = folder / "story.ink"
            source.write_text(name, encoding="utf-8")
            (folder / "story.ink.json").write_text(name, encoding="utf-8")
            jobs.append(subprocess.Popen(
                [cook, "ink", "--check", "--inklecate", compiler, source],
                cwd=root, env=env))
        results = [job.wait(timeout=35) for job in jobs]
        if results != [0, 0]:
            raise AssertionError(results)
        clean()

        def invoke(*args, error=None, environment=env):
            p = subprocess.run([cook, *args], cwd=root, env=environment, timeout=20,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            if error is None:
                if p.returncode != 0:
                    raise AssertionError(p.stdout)
            elif p.returncode <= 0 or error not in p.stdout:
                raise AssertionError(f"{args} returned {p.returncode}: {p.stdout}")
            clean()

        sprite = root / "a/hero.aseprite"
        sprite.write_text("sprite", encoding="utf-8")
        notes = root / "a/hero.layers.txt"
        notes.write_text("keep", encoding="utf-8")
        compiler.write_text("#!/bin/sh\nexit 1\n", encoding="utf-8")
        for args, error in (
            (("ink", "--check", "--inklecate", compiler, "a/story.ink"), "failed compiling"),
            (("aseprite", "--check", "--aseprite", compiler, "a/hero.aseprite"),
             "could not list the layers"),
        ):
            invoke(*args, error=error)
            invoke(*args, environment=dict(env, TMPDIR=str(root / "missing")),
                   error="cannot create a temporary directory")

        # Simulate a tool that discards the redirected listing but exits successfully.
        compiler.write_text("#!/bin/sh\nmv layers.txt discarded\n", encoding="utf-8")
        invoke("aseprite", "--aseprite", compiler, "--check", "a/hero.aseprite",
               error="cannot read layer listing")

        # A relative source and tool path must still work after changing directories.
        compiler.write_text("""#!/bin/sh
set -eu
if [ "$2" = --list-layers ]; then
    echo body
else
    cp hero.aseprite hero.png
    echo metadata > hero.json
fi
""", encoding="utf-8")
        invoke("aseprite", "--aseprite", "./compile", "a/hero.aseprite")
        invoke("aseprite", "--aseprite", "./compile", "--check", "a/hero.aseprite")
        (root / "a/hero.json").write_text("old", encoding="utf-8")
        invoke("aseprite", "--aseprite", "./compile", "--check", "a/hero.aseprite",
               error="differs from a fresh export")
        if notes.read_text(encoding="utf-8") != "keep":
            raise AssertionError("temporary layer listing overwrote project notes")


if __name__ == "__main__":
    check(Path(sys.argv[1]).resolve())
