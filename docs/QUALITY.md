# Lighting quality and measurement

The default `full` setting preserves the existing renderer. All presets use the same
sprite texels, projection, camera and UI resolution. An effect still needs to be
enabled by the scene.

| Preset | Ground blobs | Silhouettes | Terrain and point-light shadow tracing | Bloom | Height fog |
|---|---|---|---|---|---|
| full | yes | yes | yes | yes | yes |
| soft | smooth | yes | five sun rays, usual point lights | yes | yes |
| balanced | yes | yes | off | yes | yes |
| low | yes | off | off | off | off |

Try the dusk garden from the repository root after configuring a build preset.

```sh
cmake --build --preset linux-gcc-dev --target obskur_player obskur_quality
build/linux-gcc-dev/bin/obskur_player games/courtyard-dusk --quality balanced --resolution 640x360
```

Pass `--quality full`, `--quality soft`, `--quality balanced` or `--quality low` to the player.
In native code, `engine.setQuality({.bloom = false})` keeps full shadows and
fog. To edit one feature while retaining other settings, copy `engine.quality()`,
edit it and call `setQuality`. Changes take effect on the next render.
Scene environment data remains unchanged. The F1 heightfield debug view
continues updating the field for inspection even when tracing is disabled.
Lower settings reduce rendering work. They can retain existing texture storage.

## Preview atmosphere and colour

In an editor build open **F1 → Environment → Atmosphere**. Stop the clock
with Day length set to zero and keep the camera still. Preview each effect by
moving its cap or strength to zero and back. Set exposure to zero for neutral
brightness. Use a lit scene with emissive art, positive bloom intensity, a
light shaft, height fog and a grading LUT to see all six controls. A quality
preset can disable bloom or fog regardless of these controls.

| Environment JSON key | Range | Default | Effect |
|---|---|---|---|
| `bloomSpread` | 0–1 | 1 | Half, quarter and eighth resolution halos contribute with weights 1, spread and spread squared. |
| `bloomCap` | 0–64 | 64 | Limit the brightest linear RGB channel of the combined halo after banding. |
| `shaftCap` | 0–64 | 64 | Limit each shaft's peak linear RGB after sun fade. Overlapping shafts still add. |
| `fogCap` | 0–1 | 1 | Limit opacity after noise and dithering. Fog max still shapes the density curve before banding. |
| `exposure` | −8–8 | 0 | Each stop doubles linear scene colour before clipping and sRGB encoding. |
| `gradeStrength` | 0–1 | 1 | Mix the encoded frame with the result of the A/B LUT blend before vignette and palette mapping. |

Use **full** quality to compare the [dusk](../tests/render/goldens/atmosphere_dusk_plain.png)
and [night](../tests/render/goldens/atmosphere_night_plain.png) studies with
[bloom at dusk](../tests/render/goldens/atmosphere_dusk_glow.png) and
[bloom at night](../tests/render/goldens/atmosphere_night_glow.png).
The render fixture uses a three-tone flame and an emissive cyan warning with
a dark border. Both participate in scene shading. It uses −0.65 stops,
spread 0.65, halo cap 0.075, shaft cap 0.09, fog cap 0.16 and grade strength
0.4. The test samples the flame, warning stroke and dot, and a cliff below
the fog line beside a clear plateau. Height fog depends on elevation, so
distant cliffs need a lower base to receive more fog than the foreground.
These limits preserve headroom in the study. They cannot guarantee contrast
for arbitrary art, overlapping lights, exposure or palette choices.

## Reproduce a sweep

Use a release build for hardware comparisons. Substitute the executable path
for the selected platform. Supply a fresh destination directory.

```sh
cmake --build --preset linux-gcc-release --target obskur_quality
python3 tests/quality_sweep.py build/linux-gcc-release/bin/obskur_quality quality-results
```

The script launches a fresh process for Full, Balanced and Low at 240×135, 640×360 and
1280×720. Each run uses Cinder Orchard at dusk, a 960×540 world target,
terrain shadows, bloom intensity 1.5 and fog density 0.03 below height 30.
The camera pans from left to right over the same terrain. The script checks
that all runs used the same renderer, camera path and simulation state.
High-DPI displays can have a larger drawable than the logical viewport.
Compare `drawablePixels` and keep display scaling constant.

For a single combination, run the executable directly.

```sh
build/linux-gcc-release/bin/obskur_quality full 1280 full-1280.json
```

Each report contains the renderer, vendor, GL version, timer precision in
bits, camera origins and 120 samples after 16 warm-up frames. GL elapsed
queries cover each world pass, UI rasterization and final output. Fog shares
the atmosphere pass with light shafts. The total sums these intervals for
each frame, excluding the editor, presentation wait, readback and CPU work.
The median averages the middle pair. P95 uses the 114th sample in sorted
order. Capture waits for each frame's results to avoid repeating delayed
samples. The interactive player keeps its asynchronous timing path.

## Inspect texture storage

Open **F1 → Render → Texture allocations** in an editor build. Expand a
subsystem to see each live texture's label, GL name, dimensions and byte
count. **Reset peak** starts a new interval at the current total. Try a map
change or quality switch and check whether memory settles after warm-up.

Tracking is on for editor and debug builds. Production builds with the
editor disabled skip bookkeeping by default. The render tests and benchmark
explicitly enable tracking before creating the first texture, even in release.
The tracker assumes a single GL context on the render thread.

Each JSON report includes a `textureStorage` object.

- `startupPeakBytes` covers creation through the 16 warm-up frames.
- `peakBytes` covers the 120 measured frames, including textures already live
  at the beginning. A replacement counts both copies until the old one dies.
- `currentBytes`, `count`, `byGroup` and `textures` describe the live set at
  the end of the pan. The executable fails if any tracked textures survive
  engine teardown.

The engine counts one mip level at the requested width × height × layers or
depth × bytes per texel (including four bytes for Depth24 by convention).
Arrays count their full allocated capacity. The window backbuffer, external
ImGui textures, buffers, driver padding and physical residency are outside
this metric. OpenGL 3.3 lacks a portable residency measurement, so
`peakResidentTextureBytes` stays null. M28.2 covers hardware profiling
where supported.

## Hardware timing evidence

Use **Full** for this scene on the tested RTX 5080. It keeps all effects and
at 1280×720 the measured P95 was 0.125 ms. Balanced and Low are supported
fallbacks when the shadow or post-processing passes exceed a frame budget.
Test the intended scene and device before applying these results elsewhere.

The Windows 11 sweep supplied for PR #130 used a GeForce RTX 5080,
NVIDIA 621.40, OpenGL 3.3 and 64-bit elapsed queries. The test procedure
used `windows-mingw-release` at `dda7a12` before allocation reporting.
All nine runs shared the same camera path and final simulation hash
`13076225105190821254`. Values are median / P95 summed GPU time in ms.

| Viewport | Full | Balanced | Low |
|---|---:|---:|---:|
| 240×135 | 0.116752 / 0.121184 | 0.081216 / 0.084512 | 0.054640 / 0.057472 |
| 640×360 | 0.118032 / 0.121760 | 0.081920 / 0.085344 | 0.054176 / 0.057600 |
| 1280×720 | 0.120640 / 0.124576 | 0.084896 / 0.088192 | 0.057328 / 0.060800 |

## Allocation baseline

A separate Linux GCC development sweep with Mesa 25.0.7 llvmpipe measured
the following engine-requested bytes. In all nine fresh processes the
startup peak, measured peak and closing live total matched. These values
come from instrumented engine calls. The earlier Windows timing reports
contain no allocation data.

| Viewport | Full | Balanced | Low |
|---|---:|---:|---:|
| 240×135 | 43,249,224 | 43,249,224 | 40,591,944 |
| 640×360 | 44,041,224 | 44,041,224 | 41,383,944 |
| 1280×720 | 46,806,024 | 46,806,024 | 44,148,744 |

Full and Balanced used 20 textures. Starting in Low avoided five bloom
textures (2,657,280 bytes). Switching to Low after warming Full keeps those
textures for reuse. The UI target accounts for the difference between sizes.

The render suite allows 48 MiB (50,331,648 bytes) through startup for
the Full 1280×720 dusk fixture and requires a flat peak when moving to the
other end of the pan. This leaves 3,525,624 bytes of headroom, less than
one additional 960×540 RGBA16F surface. Re-run the sweep and review the
breakdown before changing this scene-specific limit.

## Soft contacts and sun shadows

Use `--quality soft` for smooth contact edges and wider sun shadows.
In a native project, copy `engine.quality()`, change `softShadows` and call
`setQuality`. Local and Blobs modes can use the smoother contacts alone.
The default Full setting retains the two-step contact disc and one sun ray.

| Painted shading | Ground contacts | Full | Soft |
|---|---|---|---|
| ![Painted steps](../tests/render/goldens/steps_painted.png) | ![Contacts](../tests/render/goldens/steps_contacts.png) | ![Crisp](../tests/render/goldens/steps_crisp.png) | ![Soft](../tests/render/goldens/steps_soft.png) |

Look below the warden beside the steps and behind the four posts.
The first view keeps the painted risers and scene lighting with contact
and terrain shadows disabled. The second adds contact discs. The last two
add heightfield tracing. The test places a circular blocker at each post
and moves the warden along the path below the stairs. The stair treads
are sprite art. The separate plateau test checks physical elevation changes.

Soft uses the same depth check as Full. Its contact disc fades smoothly
from 32% of the radius to the rim. Sun visibility averages a centre ray and
four fixed offsets around it. Each ray has at most 24 samples. The spread
shrinks near the horizon and the dither stays anchored in world coordinates.
This preserves narrow contacts and spreads distant edges. Five samples can
still show bands. Silhouettes and point-light sampling are unchanged.

### Measured cost

Run the following from the root with a fresh destination per run.

```sh
bin=build/linux-gcc-dev/bin/obskur_quality
"$bin" full 640 full-a.json
"$bin" soft 640 soft-a.json
"$bin" soft 640 soft-b.json
"$bin" full 640 full-b.json
```

The Linux GCC development sweep used Mesa 25.0.7 llvmpipe (LLVM 19.1.7)
on a two-CPU cloud allocation. Each row pools 240 samples from the two
runs after warm-up. P95 is the 228th sorted sample. Times in ms are GL
elapsed queries on a software renderer. The original dusk sweep has a
960×540 world target at a 640×360 viewport and excludes the test-only
warden and post blockers.

| Mode | Shadows median | Shadows P95 | All passes median | All passes P95 |
|---|---:|---:|---:|---:|
| Full | 54.717 | 85.214 | 141.219 | 235.889 |
| Soft | 249.372 | 296.098 | 333.932 | 391.340 |

Soft added 194.655 ms to the median shadow pass here (4.56× the Full
cost). Every run used the same camera path, simulation hash and 44,041,224
peak requested texture bytes. The RTX measurements above predate Soft.
Measure on the intended GPU before choosing this option.
