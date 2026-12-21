# Finite map travel experiment

## Decision for M25.2

Keep finite maps and a single active scene. Allow the game to request one
destination in advance. A simple warp remains available when the next map
is unknown. Prepare the destination off-thread and activate it on the main
thread at a simulation boundary. The experiment changes no game behaviour.

Reconsider E8 if repeated Release runs on the target machine exceed the
[500 ms warp budget](ARCHITECTURE.md#19-performance-budgets-mid-range-laptop-igpu-60-hz)
after preloading, or if the whole-map run adds more than 128 MiB of sampled
resident memory over the window run. The latter is a proposed investigation
threshold for this route. First rule out leaked entities and atlas growth.
A continuous landscape with no transition screens would need a separate
experiment with overlapping chunks and a 16.67 ms frame deadline at 60 Hz.

## Release measurements

The test host was an AMD EPYC 9V74 cloud VM with two CPUs of quota and
8 GiB of RAM, Debian 13 x86-64, GCC 14.2 `-O3 -DNDEBUG`, editor off and
SDL offscreen. Mesa 25.0.7 llvmpipe used LLVM 19.1.7 and two worker threads.
This is a software-rendering baseline. The target remains a 60 Hz
mid-range laptop with integrated graphics. No new laptop or RTX 5080
measurements were taken.

Three invocations produced nine measured laps per policy. The medians
pool all arrivals, including the inn. Times are milliseconds. Peak RSS is
the largest sampled resident byte count. The worst frame is the larger of
the two worst columns.

| Policy | Arrivals | Median load | Median first | Worst first | Worst approach | Mean crossing total per lap | Peak RSS (bytes) |
|---|---:|---:|---:|---:|---:|---:|---:|
| Warp | 36 | 20.39 | 26.66 | 175.39 | 81.32 | 112.60 | 127,254,528 |
| Preload | 36 | 18.16 | 24.92 | 33.89 | 142.45 | 88.93 | 126,836,736 |
| Window | 117 | 5.86 | 11.45 | 68.96 | 134.03 | 161.10 | 118,833,152 |

All 36 neighbour requests were ready when travel began. The median gain
was modest. The first run had the largest outliers in every policy, and
the slowest preloaded frame happened before travel. No cause was isolated.
Windowing reduced peak sampled memory by about 8 MiB but increased total
crossing time in each run. Even the slowest synchronous arrival was within
500 ms on this host. These results favour keeping the simpler map layout
and giving games control over when to request a known destination. Repeat
on the target device with production assets before setting a hardware budget.

## Route

[The driver](../tests/world_scale.py) creates two temporary projects from
The Hollow Bell and the River vegetation prefabs. The circuit goes from a
wood to a ridge, through an inn and along a bank back to the wood. Each
outdoor strip covers 128 × 32 cells in four equal sections. Each section
has 16 trees, 48 heather plants and four live slimes. The 32 × 32 inn
has the indoor flag and no vegetation or enemies.

| Policy | Resident area | Crossings per lap |
|---|---|---:|
| Warp | One whole map, synchronous destination request | 4 |
| Preload | Whole map plus the next Tiled asset requested four frames before crossing | 4 |
| Window | One 32 × 32 section, replaced at every boundary | 13 |

The window approximates chunk streaming by partitioning the same terrain
into finite Tiled files. It measures the cost of smaller working sets and
more frequent activation. Each swap rebuilds the scene. Seamless streaming
would also need boundary stitching, neighbouring chunks for visibility and
physics, and rules for actors moving between chunks. This experiment cannot
predict the cost of those features.

The driver launches [the probe](../apps/player/world_scale.cpp) in a fresh
process per policy with one decode worker. It follows the authored Warp destinations
using immediate travel, visits each section centre and runs four approach
frames per section. Each frame has one simulation step and a 320 × 180
render with synchronous readback. The first lap warms the renderer and file
cache. Three measured laps give 52 approach frames per lap plus one arrival
frame per crossing. There is no fade, audio device, intro or autosave.

- **Load** uses the engine travel timer through placement. Preloading moves
  some decode work into approach frames. A late destination still waits.
- **First frame** starts before travel and includes load, the first step,
  rendering, readback and presentation. **Worst** includes approach frames
  too. Crossing time per lap sums arrival frames and averages across laps.
- **Resident bytes** sample the whole process after each frame, including
  the software driver on this host. Linux reads resident pages from
  `/proc/self/statm`, Windows uses the working set and macOS uses the task
  resident size. Sampling can miss transient peaks within a frame. These
  numbers do not measure physical VRAM or prove long-term stability.

## Reproduce

From the repository root with Python 3.10+ and a display, run the following
commands. The driver prints a JSON report with per-crossing samples and
summaries. Use a fresh filename for each capture.

```sh
cmake --preset linux-gcc-release
cmake --build --preset linux-gcc-release --target obskur_world_scale
python3 tests/world_scale.py build/linux-gcc-release/bin/obskur_world_scale > build/scale.json
```

On Windows in PowerShell, use the same generator as the MinGW player.

```powershell
cmake --preset windows-mingw-release
cmake --build --preset windows-mingw-release --target obskur_world_scale
python tests/world_scale.py .\build\windows-mingw-release\bin\obskur_world_scale.exe | Out-File -Encoding utf8 build\scale.json
```

Use `--test` for the CTest render check. It verifies destinations, live
populations, indoor state, measurement consistency and summary arithmetic,
then exercises bad input and missing maps in the temporary copy. CI uses
no timing cutoffs.

## Travel endurance

Run the M25.5 test from the repository root. It needs a scripting build,
Python 3.10 or later and a GL context. CTest includes it under the render
label. A manual run can also keep the per-crossing JSON.

```powershell
cmake --preset windows-mingw-dev
cmake --build --preset windows-mingw-dev --target obskur_travel_endurance
python tests/travel_endurance.py .\build\windows-mingw-dev\bin\obskur_travel_endurance.exe --test --output build\endurance.json
```

```sh
cmake --preset linux-gcc-dev
cmake --build --preset linux-gcc-dev --target obskur_travel_endurance
python3 tests/travel_endurance.py build/linux-gcc-dev/bin/obskur_travel_endurance --test --output build/endurance.json
```

[The driver](../tests/travel_endurance.py) copies The Hollow Bell into a
temporary directory and supplies a separate preference path. The
[runner](../apps/player/travel_endurance.cpp) opens a chest, changes a
door's destination spawn and completes a quest. Each ten-crossing lap
recruits Fenn, enters the inn by prepared travel and returns to town by
ordinary warp five times. The player saves, dies and reloads on crossing
five, then dismisses Fenn before crossing six. The rain stops inside and
resumes outside. Every return attempts to loot the chest again.

### Pass conditions

The first lap warms the renderer and allocator. The second supplies ten
reference samples. The next ten laps give 100 measured crossings. Every
sample must match the corresponding phase for live maps, assets, asset
references, physics bodies, entities, party size, world and asset listener
counts, systems, textures and tracked texture bytes. Every live entity in
this two-map fixture must belong to either the party or the active map.
The runner checks one chest event, one key, the changed door, the quest
state and reward flag, one death event per lap, a living player after
recovery and zero tracked textures after shutdown. The listener counts
cover the world and asset APIs. Dispatch through EnTT is checked through
the observed chest and death events.

The sampled process RSS peak may exceed the second lap's peak by at most
64 MiB. This is a regression threshold for the small fixture, allowing
allocator and driver variation while staying below the 128 MiB scale
investigation threshold. Sanitizer builds use 384 MiB to accommodate
quarantined allocations and instrumentation. Both use the same exact
ownership checks. RSS is sampled after settling each arrival. Short
in-flight spikes can escape sampling.

Load time comes from the engine. Arrival time spans activation through
the first rendered frame, excluding advance preparation, the subsequent
loot attempt and checkpoint recovery. The routes have different contents,
so their timings cannot isolate the effect of preloading. No wall-clock
time is a CI performance gate. The `--test` option checks both RSS limits,
injects invalid samples and removes the destination from the temporary
project to verify failure.

### Local results

Three independent runs used the Linux cloud host described above with
GCC 14.2, the editor enabled, `-O0 -DNDEBUG`, SDL offscreen and Mesa
llvmpipe. Runs two and three shared CPU time with a build. These are
software-rendered endurance measurements. Target hardware timings remain
unmeasured.

| Run | Warm peak bytes | Measured peak bytes | Growth bytes | Inn median / worst arrival (ms) | Town median / worst arrival (ms) |
|---|---:|---:|---:|---:|---:|
| 1 | 121,491,456 | 121,794,560 | 303,104 | 11.47 / 24.77 | 14.93 / 73.12 |
| 2 | 121,856,000 | 121,929,728 | 73,728 | 14.85 / 52.03 | 20.78 / 57.08 |
| 3 | 121,069,568 | 121,360,384 | 290,816 | 16.12 / 81.53 | 20.79 / 107.70 |

All 300 measured crossings and 30 recovery cycles passed. Each settled
sample held one map, one world listener, six asset callbacks, 20 systems
and 17 tracked textures totalling 20,675,080 bytes. Entity counts ranged
from one in the inn alone to four in town with Fenn and both props.
