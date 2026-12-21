# The Silent Chapel · Painterly review

[Play either style](../../games/chapel/README.md) · [Classic review](CLASSIC.md) · [Production brief](BRIEF.md)

![Painterly HUD and orchard](../../tests/render/goldens/chapel_painterly_hud.png)

The game keeps M17's 240-unit view. Painterly draws four texels per world
unit on a 960×540 world target. Its 640×360 interface scales separately.
The full-frame HUD and combat examples here were captured at 1280×720.

## Compare the same route

Follow the rider's gaze east to the warm doorway. In the nave, look for
the red runner. The blue bell is a separate object to the left of the Warden.
The cloister's lamps lead back to Rill. Each pair uses the same inputs, spawn
points and movement targets. The fixed camera for the orchard comparison is
at (−22, 130). Compare the positions of the actor's feet, gate and tree.

| Checkpoint | Classic | Painterly |
| --- | --- | --- |
| Orchard midpoint | ![Classic Orchard midpoint](../../tests/render/goldens/chapel_classic_pan.png) | ![Painterly Orchard midpoint](../../tests/render/goldens/chapel_painterly_pan.png) |
| Rill | ![Classic Rill](../../tests/render/goldens/chapel_classic_orchard.png) | ![Painterly Rill](../../tests/render/goldens/chapel_painterly_orchard.png) |
| Chapel entrance | ![Classic Chapel entrance](../../tests/render/goldens/chapel_classic_approach.png) | ![Painterly Chapel entrance](../../tests/render/goldens/chapel_painterly_approach.png) |
| Scribe | ![Classic Scribe](../../tests/render/goldens/chapel_classic_nave.png) | ![Painterly Scribe](../../tests/render/goldens/chapel_painterly_nave.png) |
| Bell and Warden | ![Classic Bell and Warden](../../tests/render/goldens/chapel_classic_crypt.png) | ![Painterly Bell and Warden](../../tests/render/goldens/chapel_painterly_crypt.png) |
| Area warning | ![Classic Area warning](../../tests/render/goldens/chapel_classic_toll.png) | ![Painterly Area warning](../../tests/render/goldens/chapel_painterly_toll.png) |
| Bolt warning | ![Classic Bolt warning](../../tests/render/goldens/chapel_classic_cinder.png) | ![Painterly Bolt warning](../../tests/render/goldens/chapel_painterly_cinder.png) |
| Return | ![Classic Return](../../tests/render/goldens/chapel_classic_cloister.png) | ![Painterly Return](../../tests/render/goldens/chapel_painterly_cloister.png) |

The gold circle encloses Toll's danger area. Cinder's line points to Sedge's
feet at commitment. Both shots use the actual startup phase and check the
target entity and boss bar. In the Painterly view the bar sits below the
objective and health panels, clear of the warnings. The ability frames
leave room for the name and available charge. The two styles keep identical
gameplay records, including the short objective wording.

## Build and edit

`games/chapel` owns all four maps, Ink, Lua and RPG records. The
[staging tool](painterly.py) copies that source tree and applies
[the art folder](painterly/) over the copy. Use a fresh destination each
time. Changes in a staged copy do not flow back into the source. Make
durable changes in the source, then stage again. The [handoff tests](test_brief.py)
compare the shared files byte for byte, regenerate metadata from Classic and
check that collision and interaction settings survive the transformation.

The [drawing code](paint.py) and [courtyard sheets](../courtyard/draw.py)
supply the art under the ownership and rights limits in the production brief.
The environment pass draws layered foliage, individual blossoms, chipped
paving, weathered stone, slate and ivy. Lit glass uses emissive companion
sheets. A distant backdrop continues past the finite island. Water replaces
the lowest terrain finish at the same elevation. A separate particle pool
drops petals around the tree, and the environment controls wind, ripples
and mist. The [riverbank view](../../tests/render/goldens/chapel_painterly_bank.png)
shows the water outside the playable path. Sedge's keyed animation, the bell,
Scribe and floor decorations retain the Classic grid at fourfold density.
They have no extra animation frames. The new HUD uses a gold nine-slice
with teal corner studs and the existing live bindings.

The game needs only Python's standard library for staging. Rebuilding the
drawing sources also uses Pillow (tested with 13.0.0). Run from the repository
root. Choose a fresh export directory and review it before updating committed art.

```powershell
python -B art/chapel/painterly.py --export build/paint-review
python -B art/chapel/painterly.py --check
python -B art/chapel/test_brief.py
cmake --build --preset windows-mingw-dev --target obskur_render_tests
$env:OBSKUR_CHAPEL_TIMING = "1"
.\build\windows-mingw-dev\bin\obskur_render_tests.exe -tc="*Silent Chapel: Painterly*"
Remove-Item Env:OBSKUR_CHAPEL_TIMING
```

## Measurement

Linux GCC 14.2 editor build (`-O0 -DNDEBUG`), hidden 1280×720 window, Mesa
25.0.7 llvmpipe on two CPU threads. These are wall times for `Engine::step`
including presentation and test readback. Each sample discards five warm-up
frames and reports the median and nearest-rank p95 of the next 60. PNG
encoding is outside the timed interval.

The five route captures drew 55, 76, 20, 20 and 43 batch quads respectively
at the orchard spawn, approach, nave, crypt and cloister. Each drew another
428 terrain quads. The approach was the densest route capture. Hold the
comparison pose with zero simulation steps for the first measurement. The
second advances one fixed step per frame at the orchard midpoint, ending
with 77 batch quads including 37 petals.

| View | Median | p95 | Live texture bytes | Atlas bytes included |
| --- | ---: | ---: | ---: | ---: |
| Chapel approach, held | 202.607 ms | 248.123 ms | 94,406,152 | 67,108,864 |
| Orchard midpoint, moving petals | 209.459 ms | 250.650 ms | 94,406,152 | 67,108,864 |

Texture counts use the [render thread tracker](../../engine/src/gfx/texture_memory.hpp).
They exclude driver padding, actual residency, external UI textures and the
window backbuffer. These software results cannot predict target GPU frame
time. The eight crossings in the timed two-route run took 245.2–377.2 ms.
An earlier development run logged a 560.7 ms nave-to-crypt crossing, exceeding
the 500 ms budget. Keep transition time under observation, especially with
CPU contention. No hardware or independent creator review is claimed.
