# Profiling a frame with Tracy

[Engine guide](ENGINE_GUIDE.md) · [Other measurements](guide/tools.md#diagnostics-and-measurements) · [Roadmap](ROADMAP.md#m281-tracy-profiling)

Use this when a frame hitches or a particular scene is expensive. For
example, you can follow a trip from a map load on the main thread to
worker decoding, then compare the CPU cost of submitting lights with
the GPU time spent drawing them. No game code or assets need to change.

## Set up a separate build

Use a normal development toolchain, Python 3.10+ and an OpenGL 3.3 core
context. Start in the repository root. Download the matching
[Tracy v0.15.1 tools](https://github.com/wolfpld/tracy/releases/tag/v0.15.1)
for your machine. On Windows x64 extract `windows-0.15.1.zip` into
`build/tracy-tools`. That directory should directly contain
`tracy-profiler.exe`, `tracy-capture.exe` and `tracy-csvexport.exe`.

```powershell
$build = "build/windows-mingw-tracy"
cmake --preset windows-mingw-dev -B $build -DOBSKUR_TRACY=ON
cmake --build $build --target obskur_player obskur_render_tests obskur_travel_endurance
$bin = Join-Path $build "bin"
$tools = "build/tracy-tools"
$out = Join-Path $build ("captures-" + [guid]::NewGuid().ToString("N"))
python -B tests/profile_capture.py $bin $tools $out
```

On Linux extract the same version's Linux tools into `build/tracy-tools`
and make the two command-line programs executable. Run with a display
or prefix the last command with `xvfb-run -a` on a headless Mesa host.

```sh
cmake --preset linux-gcc-dev -B build/linux-tracy -DOBSKUR_TRACY=ON
cmake --build build/linux-tracy --target obskur_player obskur_render_tests obskur_travel_endurance
python3 -B tests/profile_capture.py build/linux-tracy/bin build/tracy-tools build/linux-tracy/captures
```

Use a **new output directory** on each run. Add `--smoke` for the
one-frame editor check. On macOS use `macos-clang-dev`, the macOS
tools and `--cpu-only`. Tracy disables OpenGL timestamps on Apple
because they can be unreliable. The same flag permits a CPU-only
capture on drivers with zero timestamp precision. The verifier still
rejects partial GPU coverage if any GPU timings are present.

## Record and inspect

[profile_capture.py](../tests/profile_capture.py) starts a separate
local recorder for each process, waits for a connection before creating
the engine, and checks exported timings and plots. It writes one
`.tracy` and one `.log` per run, the [travel report](WORLD_SCALE.md)
as `travel.json` for a full run, and `summary.json` after verification.

| Trace | Reproduction | What to inspect |
|---|---|---|
| `editor` | Millrace, F1 overlay visible, 12 fixed steps in one frame | Expand Editor → Editor panels. Compare GPU Editor with UI, which draws the game HUD. |
| `endurance` | [M25 route](../tests/travel_endurance.py) with 10 warm-up, 10 baseline and 100 measured crossings | Find Travel, then Load map, Apply map and waits. Follow save and restore work across crossings. |
| `classic`, `painterly` | [M27 campaign tests](../tests/render/chapel_test.cpp) play both endings in each style | Compare matching views and passes. These tests also read back images and recreate the engine in one process. |

Open any trace in the matching Tracy viewer. For a live session, start
`& "$bin/obskur_player.exe" games/chapel --engine-assets assets` and
connect the viewer to `127.0.0.1` (default port 8086 with no other
client running). In the game open **F1 → Profiler** to check the
connection. Set `TRACY_PORT` to an unused port in the game's environment
and use that port in the viewer if needed. Local discovery is disabled.

1. Select a long frame on the timeline. Frame marks follow presentation.
   Check **Swap buffers** for time waiting on presentation. A single
   render may include zero, one or several **Fixed update** zones.
2. Expand a fixed update. [Scene](../engine/src/sim/scene/scene.cpp)
   times each phase including event dispatch and destruction.
   [Scheduler](../engine/src/sim/scene/scheduler.cpp) times registered
   systems, including custom ones, inside the phase. The JSON uses
   `phase.physics` and `system.physics` to keep these distinct.
3. Compare **Wait for assets** and **Wait for jobs** with **Asset read
   and decode** on workers and **Asset finalize** on the main thread.
   A wait zone includes the cost of checking for completion. Look at
   duration before concluding that work actually blocked.
4. Match the CPU and GPU rows for each [pass](../engine/src/render/pipeline.cpp).
   CPU time includes driver calls. GPU time comes from timestamp queries.
   Check **Read back world**, **Read back UI**, **Read back window** and
   **Wait for GPU timer** separately when present. The last one marks
   reuse of a timer slot whose result was still pending.
5. Inspect **Frame arena bytes used** after sprite extraction, **Frame
   arena heap allocation** events and the cumulative block count per
   arena. The **Texture storage** memory pool tracks requested texture
   bytes using the [texture ledger](../engine/src/gfx/texture.cpp).
   Start recording before engine creation for a complete lifetime.
   These counters exclude other heap traffic and physical GPU residency.
   See [quality measurements](QUALITY.md#inspect-texture-storage).

In the summary, divide `total_ns` by `count` for the mean duration
in nanoseconds. CPU times include child zones. Threads and the GPU can
overlap, so adding their times together overstates frame cost. Use the
original timeline to locate individual spikes.

## Isolation and troubleshooting

* `OBSKUR_TRACY` defaults to `OFF`. Only opted-in editor builds fetch
  the [pinned client](../cmake/Dependencies.cmake). Use the regular
  release preset in its own directory for a build without either
  dependency. Changing a CMake preset alone can leave a cached option
  in an existing build directory.
* The client listens on loopback only. Sampling, broadcast, system
  tracing, crash handling, call stacks and source transfer are disabled.
  Treat recordings as private development data. They can include local
  paths, asset names and host details. Review them before sharing.
* The automatic recorder sets `OBSKUR_TRACY_WAIT_MS=15000` for each
  child. The default is zero for interactive use. Invalid values outside
  the integer range 0–30000 or a connection timeout fail startup in an
  instrumented build. For a timeout check the route log, matching tools,
  loopback access and port availability. Close other capture clients.
* On supported drivers [gfx](../engine/src/gfx/profile.cpp) creates
  the query pool on the first connected frame, polls results after each
  swap and drains pending queries at connected context teardown. Tracy
  supports 256 GPU contexts per process. Restart the process if that
  limit is reached. Exclude profiler setup and teardown from game timings.
* No `summary.json` means verification did not finish. Check the last
  route log and the command error. A missing CPU zone can indicate a
  paused simulation, a failed test filter or a late connection. A GPU
  gap on a supported device warrants checking the driver and capture.

## M28.1 capture record

Tracy 0.15.1 on Debian 13, GCC 14.2, editor enabled, local development
cache with `-O0 -DNDEBUG`, SDL offscreen and Mesa 25.0.7 llvmpipe.
Another build shared the two CPUs. These runs check instrumentation and
route coverage. They cannot establish hardware performance budgets.

| Trace | Presented frames | Fixed updates | GPU zone events | Peak arena bytes used | Peak requested texture bytes |
|---|---:|---:|---:|---:|---:|
| Editor | 1 | 12 | 15 | 4,160 | 20,001,288 |
| Endurance | 373 | 591 | 5,222 | 31,616 | 20,675,080 |
| Classic | 327 | 1,511 | 4,578 | 6,272 | 36,587,576 |
| Painterly | 327 | 1,511 | 4,578 | 8,960 | 94,406,152 |

All twelve phases were present. The three game routes each exposed
twenty distinct system names and fourteen CPU/GPU pass pairs. The
editor frame added the Editor pass. Texture storage returned to zero
in every trace. The arena recorded one initial block per engine with
no further growth. Endurance recorded 120 trips and twelve save/load
pairs including setup. Each Chapel style created two engines, made
eight trips and completed both endings. Of the 1,511 fixed updates
per style, 1,499 reached scene physics. A fixed update can return
before advancing the world.

For an example of reading this data, the mean GPU time in `shadows`
was 4.163 ms in Classic and 64.264 ms in Painterly. The CPU system
`scripts` averaged 0.282 and 0.277 ms respectively. The Painterly
test also spent 9.055 seconds across all window readbacks. Compare the
same poses on a real GPU and separate test readbacks from interactive
play before drawing optimization conclusions.
