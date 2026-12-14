# ObskurEngine

A C++20 engine for building complete action RPGs in detailed 2D pixel art, drawn in 2:1 isometric projection with a fixed camera.
The design lives in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md), and the step-by-step plan in [docs/ROADMAP.md](docs/ROADMAP.md).

## Building

Requirements: CMake 3.28+, Ninja, and GCC 13+, Clang 17+ / AppleClang 15+, or MSVC 2022 17.10+.
Every library is fetched and pinned by `cmake/Dependencies.cmake`.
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

### Debug overlay

`dev` builds include Dear ImGui (docking branch). **F1** toggles an overlay in the top-left
corner with the FPS, a frame-time graph, the fixed steps run each frame, the total step count,
the time scale and the interpolation alpha. `release` builds contain no ImGui code at all; CI
checks that on every release job.

### Presets

Each platform (`linux-gcc`, `linux-clang`, `macos-clang`, `windows-msvc`) has these variants:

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

Configure with `-DOBSKUR_BUILD_TESTS=OFF` to skip the tests. CI runs them on every job.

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

## Code style

`.clang-format` defines the style and CI checks it with clang-format 18. `.clang-tidy` holds the
lint checks; run it against a configured build, for example `clang-tidy -p build/linux-clang-dev <file>`.
