# Lighting quality and measurement

The default `full` setting preserves the existing renderer. The two lower-cost
options are candidates pending hardware measurements. All three use the same
sprite texels, projection, camera and UI resolution. An effect still needs to be
enabled by the scene.

| Candidate | Ground blobs | Silhouettes | Terrain and point-light shadow tracing | Bloom | Height fog |
|---|---|---|---|---|---|
| full | yes | yes | yes | yes | yes |
| balanced | yes | yes | off | yes | yes |
| low | yes | off | off | off | off |

Try the dusk garden from the repository root after configuring a build preset.

```sh
cmake --build --preset linux-gcc-dev --target obskur_player obskur_quality
build/linux-gcc-dev/bin/obskur_player games/courtyard-dusk --quality balanced --resolution 640x360
```

Pass `--quality full`, `--quality balanced` or `--quality low` to the player.
In native code, `engine.setQuality({.bloom = false})` keeps full shadows and
fog. To edit one feature while retaining other settings, copy `engine.quality()`,
edit it and call `setQuality`. Changes take effect on the next render.
Scene environment data remains unchanged. The F1 heightfield debug view
continues updating the field for inspection even when tracing is disabled.
Lower settings reduce rendering work. They can retain existing texture storage.

## Reproduce a sweep

Use a release build for hardware comparisons. Substitute the executable path
for the selected platform. Supply a fresh destination directory.

```sh
cmake --build --preset linux-gcc-release --target obskur_quality
python3 tests/quality_sweep.py build/linux-gcc-release/bin/obskur_quality quality-results
```

The script launches a fresh process for each preset at 240×135, 640×360 and
1280×720. Each run uses Cinder Orchard at dusk, a 960×540 world target,
terrain shadows, bloom intensity 1.5 and fog density 0.03 below height 30.
The camera pans from left to right over the same terrain. The script checks
that all runs used the same renderer, camera path and simulation state.
High-DPI displays can have a larger drawable than the logical viewport.
Compare `drawablePixels` and keep display scaling constant.

To profile just one combination, run the executable directly under a GPU
profiler that can track per-resource texture residency.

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

## Hardware evidence still required

OpenGL 3.3 cannot portably report peak resident texture bytes. The JSON
field `peakResidentTextureBytes` remains null. Record the peak of the sum
of simultaneously resident texture allocations during the measured frames
from the hardware profiler, alongside each JSON, the profiler trace, GPU
model, driver, OS, build preset and Git commit. Keep missing measurements
explicit. Array capacity, total device memory and process RSS measure other
quantities. Software renderer timings can verify the capture pipeline only.

Select supported presets after comparing median, P95, residency and edge
quality on the target hardware. No target hardware recommendation is made
by the capture program.
