# ObskurEngine

A C++20 engine for building complete action RPGs in detailed 2D pixel art, drawn in 2:1 isometric projection with a fixed camera.
The design lives in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), and the step-by-step plan in [docs/ROADMAP.md](docs/ROADMAP.md).

**[Read the engine guide](docs/ENGINE_GUIDE.md)** to [build your first game](docs/guide/first-game.md),
[trace a frame through the engine](docs/guide/runtime.md#follow-one-frame) or
[look up a command](docs/guide/tools.md).

## Play a game

From the repository root after building the Windows MinGW development preset,
run [The Silent Chapel](games/chapel/README.md) with the stock player.

```powershell
$bin = ".\build\windows-mingw-dev\bin"
& "$bin\obskur_player.exe" games/chapel --engine-assets assets --resolution 1280x720
```

The project folder must contain `game.json`. The walkthrough covers both
endings and staging the higher-resolution Painterly version. Other projects
use the same player. Try [Ashbell Training](games/belfry/README.md) for
combat or [Millrace](games/river) for movement, lighting and water.

[The Hollow Bell walkthrough](docs/DESIGNER_WALKTHROUGH.md) covers running the game, adding an NPC quest and a warp while playing, and replaying the recorded playtest.

[Cinder Orchard](art/courtyard/README.md) is a small playable courtyard for checking isometric prop placement, light and occlusion.

## Building

Requirements: CMake 3.28+, Ninja, and GCC 13+, Clang 17+ / AppleClang 15+, or MSVC 2022 17.10+.
[Dependencies.cmake](cmake/Dependencies.cmake) pins the fetched dependencies.
The generated GL loader and local build integrations live in [third_party](third_party).
On Linux, SDL3 also needs the X11/Wayland development packages listed in `.github/workflows/ci.yml`.

```sh
cmake --list-presets                 # <platform>-debug / -release / -dev / -asan
cmake --preset linux-gcc-debug
cmake --build --preset linux-gcc-debug
./build/linux-gcc-debug/bin/sandbox
```

On Windows with MSVC, configure from a Developer PowerShell so that `cl` and Ninja are on the path.

### Windows with GCC (MSYS2 MinGW-w64)

The `windows-mingw-debug`, `-release` and `-dev` presets build with MinGW-w64 GCC from
[MSYS2](https://www.msys2.org). Open the **MSYS2 UCRT64** shell (not the MSYS or MINGW64 one),
install the toolchain once, then build:

```sh
pacman -S --needed git mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
git clone https://github.com/obskure00/ObskurEngine.git
cd ObskurEngine
cmake --preset windows-mingw-dev
cmake --build --preset windows-mingw-dev
ctest --preset windows-mingw-dev                    # unit tests
./build/windows-mingw-dev/bin/demo_m1.exe --overlay
```

MinGW builds link the GCC runtime statically, so the programs also start from Explorer or a
plain command prompt. To update, `git pull` and run the build command again. CI builds the
`dev` preset this way, runs the unit tests and checks that no GCC runtime DLL is needed.

The sandbox opens an SDL3 window with an OpenGL 3.3 core context and clears it. The frame
renders into a 240×135 low-resolution target (the reference picture's size), which is upscaled to the window's device pixels.
Engine options: `--frames N` quits after N frames, `--steps N` advances exactly N
fixed steps, renders one frame and quits, `--hidden` hides the window,
`--verify-clear` reads the cleared frame back and fails if the colour is wrong,
`--overlay` starts with the debug overlay shown (`dev` builds), and
`--scale-mode integer-letterbox|integer-expand|fit` picks the upscale (default
`integer-expand`; the overlay can switch it too), and `--camera-mode pixel|smooth` picks how the
camera meets the pixel grid (default `pixel`), and `--resolution WxH` overrides the
low-resolution target (for example `--resolution 640x360`).
Use `--quality full`, `soft`, `balanced` or `low` to adjust [lighting costs](docs/QUALITY.md) independently of sprite resolution.

### M1 demo and placeholder art

`demo_m1` scrolls a field of 10,000 sprites (a 120×80-tile ground and 400 walking characters)
through the instanced quad batcher; the log and the overlay report the draw calls (one per
frame). Its art comes from `obskur_devart`, which generates a tile set and a 4-direction
character from a curated palette as PNG + JSON. The output depends only on the seed, and
`assets/devart/` holds seed 1's output:

```sh
./build/linux-gcc-debug/bin/demo_m1 --camera-mode smooth
./build/linux-gcc-debug/bin/obskur_devart --seed 1 --out assets/devart   # regenerate
./build/linux-gcc-debug/bin/obskur_devart --check assets/devart          # what CI runs
```

### M2 demo: isometric terrain

`demo_m2` draws a 48×48-cell isometric map built in code from the devart terrain sheet
(`assets/devart/terrain.png`): plateaus with south and east cliff faces, a raised block, pillars,
ramps and stairs, a pond, crates as block props, and characters walking at the height of the
ground under them. With the F1 overlay open, it shows what is under the cursor: the surface, its
nearness and the world position and height it reconstructs to.

```sh
./build/linux-gcc-dev/bin/demo_m2
```

### All demos

The standalone M1–M13 demos live in `bin/` (`.exe` on Windows). Each takes the engine options above,
and most take `--autopilot`, which plays the demo by itself and logs its acceptance check (CI
runs them all).

| Demo | Milestone | What it shows |
| --- | --- | --- |
| `demo_m1` | M1 | 10,000 sprites, pixel-perfect camera |
| `demo_m2` | M2 | isometric multi-level terrain, nearness and height under the cursor |
| `demo_m3` | M3 | a character walking, jumping onto ledges, falling off cliffs; `--record`/`--replay` |
| `demo_m4` | M4 | a Tiled map with an animated hero, hot reload |
| `demo_m5` | M5 | a lit night scene with torches; `--bench` measures the shadows |
| `demo_m6` | M6 | blob, silhouette and ray-marched sun shadows through a fast day (T toggles) |
| `demo_m7` | M7 | a day/night cycle with the dusk preset, fog, clouds, bloom |
| `demo_m8` | M8 | the living world: swaying trees, the river, zones, ambience |
| `demo_m9` | M9 | title screen, options, rebinding, pause menu |
| `demo_m10` | M10 | Lua scripting: the intro and chapel door; edit the scripts while it runs |
| `demo_m11` | M11 | the project template run as a game; F2 switches English/German |
| `demo_m12` | M12 | an arena: slash (J), bolt (L), bomb (U), roll (K), interact (E), character screen (I) |
| `demo_m13` | M13 | a two-map crypt with a companion: slash (J), switch leader (Tab); patrols, a boss, the minimap |

For example, on Windows with the release preset:

```sh
cmake --preset windows-mingw-release
cmake --build --preset windows-mingw-release
./build/windows-mingw-release/bin/demo_m13.exe
```

### Debug overlay

`dev` builds include Dear ImGui (docking branch). **F1** toggles an overlay in the top-left
corner with the FPS, a frame-time graph, the fixed steps run each frame, the total step count,
the time scale and the interpolation alpha. `release` builds contain no ImGui code at all; CI
checks that on every release job.

### Presets

Each toolchain (`linux-gcc`, `linux-clang`, `macos-clang`, `windows-msvc`, `windows-mingw`) has these variants:

| Variant | What it is |
|---|---|
| `debug` | Debug build |
| `release` | Release build, no editor (what ships) |
| `dev` | Release build with `OBSKUR_EDITOR=ON`: Dear ImGui and the F1 debug overlay |
| `asan` | AddressSanitizer + UndefinedBehaviorSanitizer, Linux and macOS only (`cmake/Sanitizers.cmake`) |

Run an `asan` build with the leak suppressions for system libraries:

```sh
LSAN_OPTIONS=suppressions=$PWD/cmake/lsan.supp ./build/linux-clang-asan/bin/sandbox
```

## Tests

Unit tests use doctest and live in `tests/unit/`. The `obskur_tests` executable links only the
headless modules, so it needs no window or GPU. Every test case is registered with CTest:

```sh
cmake --build --preset linux-gcc-debug
ctest --preset linux-gcc-debug       # every configure preset has a matching test preset
```

Configure with `-DOBSKUR_BUILD_TESTS=OFF` to skip the tests. The platform builds run the headless suite. See the [CI workflow](.github/workflows/ci.yml) for platform-specific checks.

### Golden-image tests

`obskur_render_tests` (in `tests/render/`) opens a hidden window with a GL 3.3 core context,
drives the engine with `Engine::step(n)`, reads the frame back and compares it with a committed
PNG in `tests/render/goldens/`, with a per-channel tolerance of at most 1. They need a display,
so they carry the CTest label `render` and run through their own test presets
(`<preset>-render`, Linux and macOS; `dev` presets also run the overlay tests). On a headless
Linux machine:

```sh
LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a ctest --preset linux-gcc-release-render
```

On a failure the test names the number of differing pixels and the first one, and writes
`<name>.actual.png`, `<name>.expected.png` and `<name>.diff.png` (differences in magenta) to
`build/<preset>/render_out/`. CI runs them on Linux under Xvfb + llvmpipe and uploads that folder
as an artifact when they fail. After an intended visual change, regenerate the goldens and
review the PNGs before committing them:

```sh
OBSKUR_UPDATE_GOLDENS=1 LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a ctest --preset linux-gcc-release-render
```

### Checking hardware rendering

The canonical images come from Mesa llvmpipe. Run the same tests on a Windows desktop
with `ctest --test-dir build/windows-mingw-dev -L render --output-on-failure`.
The runner selects a reference **before** comparing pixels. An unregistered renderer or
a scene without a matching hardware reference uses the canonical image.

The Windows profile `rtx5080-621.40` is limited to the exact GL vendor, renderer and version
in `tests/render/main.cpp`. Its lighting, blend and rasterization results were reproduced
independently on the previous engine with just the rendering corrections. Diagnostics go
under `render_out/rtx5080-621.40/`. The profile affects only tests. It cannot update the
canonical PNGs and it uses each test's original comparison tolerance.

When reviewing a new driver, check the unchanged engine first. Compare the same scenes
with llvmpipe and investigate material differences, especially at depth boundaries and
when the camera moves. Keep a separate full PNG only for a stable, reviewed difference
reproduced on a second build. Store it in `tests/render/goldens/profiles/<profile>/`
under the filename produced by `test::profilePath`. The suffix identifies the canonical
image by its dimensions and RGBA bytes. Changing the canonical image invalidates that
reference. Remove obsolete files when reviewing replacements. Always run the full
reference and hardware suites independently.

## Code style

`.clang-format` defines the style and CI checks it with clang-format 18. `.clang-tidy` holds the
lint checks; run it against a configured build, for example `clang-tidy -p build/linux-clang-dev <file>`.
