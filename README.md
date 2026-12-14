# ObskurEngine

A C++20 engine for building complete action RPGs in detailed 2D pixel art with a fixed 3/4 top-down camera.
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

On Windows, configure from a Developer PowerShell so that `cl` and Ninja are on the path.

The sandbox opens an SDL3 window with an OpenGL 3.3 core context and clears it.
Engine options: `--frames N` quits after N frames, `--hidden` hides the window,
and `--verify-clear` reads the cleared frame back and fails if the colour is wrong.

### Presets

Each platform (`linux-gcc`, `linux-clang`, `macos-clang`, `windows-msvc`) has these variants:

| Variant | What it is |
|---|---|
| `debug` | Debug build |
| `release` | Release build, no editor (what ships) |
| `dev` | Release build with `OBSKUR_EDITOR=ON` (the ImGui overlay and editor arrive in M0.6) |
| `asan` | AddressSanitizer + UndefinedBehaviorSanitizer, Linux and macOS only (`cmake/Sanitizers.cmake`) |

Run an `asan` build with the leak suppressions for system libraries:

```sh
LSAN_OPTIONS=suppressions=$PWD/cmake/lsan.supp ./build/linux-clang-asan/bin/sandbox
```

## Code style

`.clang-format` defines the style and CI checks it with clang-format 18. `.clang-tidy` holds the
lint checks; run it against a configured build, for example `clang-tidy -p build/linux-clang-dev <file>`.
