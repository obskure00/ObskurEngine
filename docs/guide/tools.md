# Commands, checks and troubleshooting

[Guide](../ENGINE_GUIDE.md) · [Authoring](authoring.md) · [First game](first-game.md)

All examples start at the repository root. Commands that write new files
use a scratch directory. Keep that directory for inspection. Use another
one for the next run. The Windows examples use PowerShell and the
**windows-mingw-dev** preset. Replace `python` with your Python 3 launcher
if needed. On Linux or macOS use the corresponding preset and drop `.exe`.

## Build and test

```powershell
cmake --list-presets
cmake --preset windows-mingw-dev
cmake --build --preset windows-mingw-dev
ctest --preset windows-mingw-dev --output-on-failure
$bin = (Resolve-Path .\build\windows-mingw-dev\bin).Path
$cook = Join-Path $bin "obskur_cook.exe"
$player = Join-Path $bin "obskur_player.exe"
$work = Join-Path $PWD ("build\lab-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $work | Out-Null
```

See [CMakePresets.json](../../CMakePresets.json) for the full matrix.
Use MinGW-w64 UCRT64 or a Developer PowerShell for `windows-msvc`.
Linux has `linux-gcc` and `linux-clang`. macOS uses `macos-clang`.
`debug` is a debugging build. `dev` adds the editor to an optimized
build. `release` omits ImGui. Unix sanitizer presets are separate.
Build the full preset before running its complete test suite.

[Top-level switches](../../CMakeLists.txt) include `OBSKUR_BUILD_APPS`,
`OBSKUR_BUILD_TESTS`, `OBSKUR_EDITOR`, `OBSKUR_SCRIPTING`,
`OBSKUR_WARNINGS_AS_ERRORS`, `OBSKUR_TRACY` and `OBSKUR_SANITIZERS`. For an ordinary
game keep apps and scripting enabled. The engine fetches pinned libraries
during configuration. Hardware graphics need an OpenGL 3.3 core context.
Aseprite, Tiled and inklecate are authoring tools. Running committed exports
does not require those applications.

## Player

```powershell
& $player games/chapel --engine-assets assets --pref-path "$work\chapel-prefs" --resolution 1280x720
& $player games/river --engine-assets assets --pref-path "$work\river-prefs" --quality balanced
& $player games/sample --engine-assets assets --pref-path "$work\smoke" --hidden --mute --steps 300
$LASTEXITCODE
```

Pass the **directory containing game.json**. See [entry.cpp](../../engine/src/app/entry.cpp)
for engine arguments and [game_project.cpp](../../engine/src/app/game_project.cpp)
for project arguments. Use one project and one value per option.

| Option | Meaning |
|---|---|
| `--engine-assets DIR` | Set the built-in asset mount. The project can override paths. |
| `--pref-path DIR` | Isolate settings, bindings, saves and development reports. |
| `--steps N` | Advance a positive number of fixed steps, present once and exit. Useful for deterministic checks. |
| `--frames N` | Exit after N rendered frames. Mutually exclusive with `--steps`. |
| `--hidden`, `--mute` | Hide the window or disable audio output. Hidden still requires a working graphics context. |
| `--resolution WxH` | Override the base target. Each dimension ranges from 1 through 4096. Use a lowercase x. |
| `--scale-mode integer-letterbox` | Integer scale with margins. `integer-expand` grows the view, `fit` fills the available fit rectangle with fractional scaling. |
| `--camera-mode pixel` | Align the view to the pixel grid. `smooth` permits subpixel camera presentation. |
| `--quality full` | Other choices are `soft`, `balanced` and `low`. See [effects per tier](../QUALITY.md). |
| `--overlay` | Show F1 at launch in an editor build. |
| `--capture-frames` | Request frame readback and the last frame's hash. Readback changes timing. |
| `--verify-clear` | Check the clear colour. Use the sandbox with no scene drawn over it. |
| `--playtest-replay FILE` | Development-only recorded input verification. Use the saved tick count. |

Use [native_player](../../tests/projects/CMakeLists.txt) for the Spin module
and [sandbox](../../apps/sandbox/main.cpp) for a minimal display check.
The [demo catalogue](../../README.md#all-demos) covers `demo_m1` to
`demo_m13`. Their private flags live in [each demo's main.cpp](../../apps/demos).

| Demo | Additional controls |
|---|---|
| M1–M2 | Shared engine arguments only |
| M3 | `--autopilot`, `--physics`, `--record FILE`, `--replay FILE` |
| M4–M5 | `--autopilot`, `--assets DIR`. M5 also has `--bench`. |
| M6 | `--autopilot` and `--hour H` |
| M7–M8 | `--autopilot`, `--assets DIR`, `--hour H`, `--shot FILE`. M7 has `--palette` and M8 has `--at X Y`. |
| M9 | `--autopilot`, `--assets DIR`, `--check-restart`. Keep the same `--pref-path` between the two runs. |
| M10–M11 | `--autopilot`. M10 accepts `--assets DIR`. |
| M12–M13 | `--autopilot`. M12 also supports `--record FILE` and `--replay FILE`. |

Use the [workflow](../../.github/workflows/ci.yml) for the correct duration
and expected outcome per demo. Demo input files and F8 reports have
different formats.

## Content pipeline

[obskur_cook](../../tools/cook/main.cpp) prints its seven commands when
called without arguments. That usage path returns a nonzero code. Check
`$LASTEXITCODE` after each operation. Keep the starter created below for
the following examples.

```powershell
$game = Join-Path $work "willow"
& $cook new --title "Willow Fen" $game
& $cook validate --engine-assets assets $game
& $cook strings --scan $game --out "$work\strings" "$game\strings\game.csv"
& $cook tiled-project --project games/sample "$work\sample.tiled-project"
& $cook tiled-project --project games/sample --check "$work\sample.tiled-project"
& $cook material art/materials/study.json 0 "$work\study"
& "$bin\obskur_devart.exe" --check assets/devart
& "$bin\obskur_devart.exe" --seed 29 --out "$work\art"
```

* **new** copies [the starter](../../templates/project). Supply
  `--template DIR` to select another. Choose a new directory. The generated
  repository workflow follows its configured `ENGINE_REF`. Pin a reviewed
  revision for a stable game build.
* **validate** checks the manifest, maps, records, prefab references,
  Lua syntax when enabled and localization keys. `--no-engine-assets`
  checks without engine files. It is an alternative to `--engine-assets`.
  A project can still contain unreachable story branches or bad media.
* **strings** takes one or more CSV files or folders. Repeat `--scan DIR`
  to search for references. Missing keys and invalid tables fail.
  `--strict` also rejects empty translation cells. `--out DIR` writes
  per-locale JSON. Review unused keys before deleting them. Lua may
  construct a key dynamically.
* **tiled-project** writes reflected Tiled types. `--project DIR` supplies
  the project context. `--check` compares an existing output. Open the
  supplied [sample project](../../games/sample/sample.tiled-project) in
  Tiled. Its [extension](../../games/sample/extensions/warps.js) adds
  **Map → Obskur: Check warp targets**. Review destinations in the Tiled
  log and validate the saved project again.
* **material** reads a sheet JSON, zero-based frame index and new output
  directory. Open `index.html` with its generated PNGs alongside it.
  The [preview](../../art/materials/README.md) isolates material response.
* [obskur_devart](../../tools/devart/main.cpp) creates seeded placeholder
  sprites and tiles. `--check` compares the chosen seed to an existing
  folder. The committed example uses seed 1.

### Export and check Aseprite and Ink

Install Aseprite and inklecate separately for this section. Provide their
absolute executable paths or make them discoverable on PATH. The example
uses **copies** of the source files. Use the compiler version for the
project, currently inklecate 1.2.1 for these stories.

```powershell
$ase = (Get-Command aseprite).Source
$ink = (Get-Command inklecate).Source
Copy-Item tests\fixtures\aseprite\hero.aseprite $work
Copy-Item games\chapel\register.ink $work
& $cook aseprite --aseprite $ase "$work\hero.aseprite"
& $cook aseprite --aseprite $ase --check "$work\hero.aseprite"
& $cook ink --inklecate $ink "$work\register.ink"
& $cook ink --inklecate $ink --check "$work\register.ink"
```

**aseprite** accepts files or folders and writes runtime PNG layers
and sheet metadata next to the source. **ink** compiles stories to
`.ink.json`. Folder discovery excludes files included by a parent story.
Copy any include tree with its relative paths. Commit the sources and
generated outputs together. In check mode fresh outputs must agree with
the committed files. An export created with a different tool can fail a
byte comparison even when it looks identical. The [hero fixture generator](../../tests/fixtures/aseprite/make_hero.py)
produces its own metadata and PNG encoding. Keep the original fixture
intact when experimenting.

## Art utilities

Use Python 3.10+ and Pillow for the art workflows. Install dependencies
in a virtual environment if needed. Use fresh paths. The samples below
work without exporting new Aseprite sources.

```powershell
python -B art/actors/actor.py preview art/actors/sedge/export "$work\ride" --pose ride
python -B art/courtyard/draw.py --check
python -B art/courtyard/draw.py --dusk-project "$work\dusk"
python -B art/courtyard/river.py "$work\millrace"
python -B art/chapel/classic.py --check
python -B art/chapel/painterly.py --check
python -B art/chapel/painterly.py --stage "$work\paint"
python -B art/chapel/trial.py art/chapel/trial/doom.json --out "$work\trial"
& $cook validate "$work\trial\Classic"
& $cook validate "$work\trial\Painterly"
& $player "$work\trial\Painterly" --engine-assets assets --pref-path "$work\trial-prefs" --resolution 1280x720
```

| Authoring source | Other modes and purpose |
|---|---|
| [actor.py](../../art/actors/actor.py) | `preview` supports `run`, `attack` and `ride`. [Export and check](../../art/actors/README.md#export-a-variation) accept a source folder, output folder, `--cook` and `--aseprite`. |
| [draw.py](../../art/courtyard/draw.py) and [river.py](../../art/courtyard/river.py) | Orchard art, dusk staging and the Millrace project. See the [reproduction notes](../../art/courtyard/README.md#reproduce-and-test). |
| [classic.py](../../art/chapel/classic.py), [painterly.py](../../art/chapel/painterly.py), [paint.py](../../art/chapel/paint.py) | Classic `--out DIR` and Painterly `--export DIR` write art. Painterly `--stage DIR` produces a project. `paint.py` supplies drawing functions. |
| [trial.py](../../art/chapel/trial.py) | Build both games from a [room plan](../../art/chapel/trial/README.md). The layout is a map ID such as `nave`. The room and keeper names are free text within the documented limits. |
| [swatches.py](../../art/materials/swatches.py) | Regenerate the material study. Review any changes to tracked exports. |

### Repository maintenance scripts

These regenerate sources or fixtures in fixed locations. Use a disposable
checkout and inspect the diff. Read the file's output paths and imports
before running `python -B path/to/script.py` from the root.

* [make_cues.py](../../assets/combat/make_cues.py) builds combat sounds.
  [make_font.py](../../assets/ui/make_font.py) and
  [make_theme.py](../../assets/ui/make_theme.py) create stock UI resources.
* [make_demo_m4.py](../../assets/maps/demo_m4/make_demo_m4.py),
  [make_demo_m5.py](../../assets/maps/demo_m5/make_demo_m5.py),
  [make_demo_m8.py](../../assets/maps/demo_m8/make_demo_m8.py) and
  [make_demo_m13.py](../../assets/maps/demo_m13/make_demo_m13.py)
  rebuild demonstration maps.
* [make_projects.py](../../tests/projects/make_projects.py) supplies
  project samples. Fixture generators cover [the hero](../../tests/fixtures/aseprite/make_hero.py),
  [layers](../../tests/fixtures/aseprite/make_layers.py), [the chapel](../../tests/fixtures/chapel/make_chapel.py),
  [meadow](../../tests/fixtures/meadow/make_meadow.py), [details](../../tests/fixtures/meadow/make_details.py),
  [Tiled](../../tests/fixtures/tiled/make_tiled.py) and [the torch](../../tests/fixtures/torch/make_torch.py).
* The handoff tests are [test_actor.py](../../art/actors/test_actor.py),
  [test_brief.py](../../art/chapel/test_brief.py) and [test_trial.py](../../art/chapel/test_trial.py).
  They also run through CTest when their prerequisites are available.

## Playtest reports

With a development player and fresh preferences, play from the beginning
and press F8. Keep the entire `playtest` folder together with the commit,
project data, build preset, bindings and initial state. The screenshot,
session log and save help explain what was visible. The replay contains
the input history and state checkpoints. Review logs before sharing them.
Recreate external actions such as editing content separately.

Reproduce the committed Hollow Bell capture from a clean checkout with
the `$bin`, `$player` and `$work` variables from [Build and test](#build-and-test).

```powershell
$recording = "tests/fixtures/playtest/hollow_bell.json"
$steps = (Get-Content -Raw $recording | ConvertFrom-Json).input.steps
& $player games/sample --hidden --mute --pref-path "$work\replay" --playtest-replay $recording --steps $steps
$LASTEXITCODE
```

Expect **Playtest matched 15 hashes** after 880 ticks and exit code zero.
A truncated recording, early stop or divergent state fails verification.
For another capture use the matching game, fresh initial state and its own
step count. A frame count does not specify a tick count. Start with the
first differing checkpoint and inspect the previous 60 ticks. Read the [route and state
description](../DESIGNER_WALKTHROUGH.md#debugging-and-playtest-reports)
and [CLI regressions](../../tests/playtest_cli.py). A matching simulation
can still draw the wrong sprite or play the wrong sound.

## Diagnostics and measurements

Run from a terminal with a working OpenGL context. Keep results for one
device, driver and build together. For a frame timeline see the
[Tracy setup and capture guide](../PROFILING.md).
[profile_capture.py](../../tests/profile_capture.py) records the editor,
M25 endurance route and both Chapel styles. [profile_cli.py](../../tests/profile_cli.py)
checks startup and malformed recordings through CTest.

```powershell
python -B tests/quality_sweep.py "$bin\obskur_quality.exe" "$work\sweep"
& "$bin\obskur_quality.exe" soft 240 "$work\soft.json"
python -B tests/world_scale.py "$bin\obskur_world_scale.exe" --test
python -B tests/travel_endurance.py "$bin\obskur_travel_endurance.exe" --test --output "$work\travel.json"
```

* [quality_sweep.py](../../tests/quality_sweep.py) verifies nine combinations
  of full, balanced and low at viewport widths 240, 640 and 1280. Each
  uses 16 warm-up frames and 120 measured frames. The separate command
  samples soft. Check the renderer and timer support before interpreting
  per-pass costs. Tracked texture storage does not measure physical VRAM
  residency. See [the measurement protocol](../QUALITY.md).
* [world_scale.py](../../tests/world_scale.py) compares finite maps,
  preloading and windowed chunks over the same route.
  [travel_endurance.py](../../tests/travel_endurance.py) checks repeated
  crossings and recovery. Their `--test` modes include negative checks.
  See [world scale](../WORLD_SCALE.md) for the tradeoffs and caveats.
* The [test presets](../../CMakePresets.json) separate ordinary tests
  from render tests. List tests with `ctest --test-dir build/windows-mingw-dev -N`.
  Select a group with `-R` or `-L render` and add `--output-on-failure`.
  Use the corresponding build directory for a different preset. A hidden
  window still requires graphics. Windows drivers may differ from the
  Linux reference images.
* The [CI workflow](../../.github/workflows/ci.yml) shows how to run
  clang-format 18, Linux Clang with AddressSanitizer and UndefinedBehaviorSanitizer,
  and Mesa render tests under Xvfb. On a configured Linux GCC release
  build try `LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a ctest --preset linux-gcc-release-render`.
  Compare failed images with the committed [goldens](../../tests/render/goldens).
  Only set `OBSKUR_UPDATE_GOLDENS=1` for intended visual changes. Inspect
  every changed reference before committing.
* With Python 3.10+ and PyYAML installed, run `python -B tests/ci_workflows.py`
  to check [workflow settings](../../tests/ci_workflows.py). CTest also
  registers [the Willow Fen example](../../tests/guide_project.py) with a
  scripting-enabled player, native example and cook. It registers
  [concurrent cook checks](../../tests/cook_checks.py)
  on Unix with the cook target. The latter uses shell stand-ins. Run a
  real export on the actual art before relying on byte comparisons.

## Troubleshooting

| Symptom | First check | Next step |
|---|---|---|
| Window opens and closes | Launch from a terminal and read the first error | Check `$LASTEXITCODE` and remove any `--frames` or `--steps` limit. |
| `no game.json` | `Test-Path .\games\river\game.json` from the repository root | Check the selected commit and pass a project directory. A map or art source folder alone is insufficient. |
| Missing built-in assets | Check `Test-Path .\assets` | Set `--engine-assets` explicitly. Check the two mount roots for overrides. |
| A script cannot find an actor | Compare capitalization and map lifetime | In Willow Fen the hero is `Player`. Resolve it again after a map change. |
| Nothing moves on startup | Check for a title screen, dialogue, pause or an editor input field | Select New game with Return in the sample. Give the game focus and check the bindings. |
| UI or sprite size looks wrong | Compare drawable size, virtual world size and UI scale | Follow [the render path](presentation.md#follow-a-pixel) before changing the art. |
| Continue fails | Check project version and slot diagnostics | Preserve the preference folder, try a clean one and inspect [save recovery](gameplay.md#map-changes-and-recovery). |
| Output exists | Inspect the previous attempt | Use a new destination. Keep any hand edits in the old copy. |
| Cannot run an art tool | Run `Get-Command` for the executable | Pass an absolute executable path and make sure the temporary directory is writable. |
| F1 or replay missing | Check the configure preset | Rebuild with editor support. A release build excludes development features. |
| Map looks right but behaves differently | Check the prefab, collision, named spawns and navigation data | Validate, enter from another map, save and return. Test from both sides of tall props. |
