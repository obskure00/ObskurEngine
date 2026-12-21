# The Silent Chapel · Classic review

[1080p still](classic.png) · [1080p camera pan](classic-pan.mp4) · [M17 courtyard](../courtyard/README.md#bell-warden-review) · [Play](../../games/chapel/README.md)

![Classic approach at eight times the world resolution](classic.png)

## Compare the route

| M17 reference | M27.2 midpoint | Chapel door |
| --- | --- | --- |
| ![Original courtyard](../../tests/render/goldens/courtyard_front.png) | ![Classic pan](../../tests/render/goldens/chapel_classic_pan.png) | ![Approach](../../tests/render/goldens/chapel_classic_approach.png) |

The original composition separates cape, tree, threat and doorway. Here
Rill waits on horseback to the left of Sedge. The Warden is in the crypt.
The rider's red cape stays clear of the spear, dark grass separates the
gold branches from the gate, and the lantern marks the entrance. In the
first pass the horse crowded Sedge and foreground ash covered the gate.
The final placements leave space between the two actors and expose the
door through the approach. The far edge of the finite map is visible in
the upper left. Rill is a stationary courier with a single mounted pose.

| Orchard | Nave | Crypt | Cloister |
| --- | --- | --- | --- |
| ![Orchard](../../tests/render/goldens/chapel_classic_orchard.png) | ![Nave](../../tests/render/goldens/chapel_classic_nave.png) | ![Crypt](../../tests/render/goldens/chapel_classic_crypt.png) | ![Cloister](../../tests/render/goldens/chapel_classic_cloister.png) |

Nell, added for the [campaign](../../games/chapel/README.md#walkthrough),
stands on the left in the nave. The character art team owns the green coat
and striped basket in `classic.py` (function `figures`). The export produces
`sprites/merchant.png`. The [Painterly export](PAINTERLY.md#build-and-edit)
scales her pivot and paints the second sheet. Compare both nave plates
to check the basket stays distinct from the lamps.

Look for the red runner under the Scribe, the blue bell beside the Warden's
oath circle and the return lights beyond the cloister trees. The runner and
circle are flat sprites. The chapel has two depth planes, a matching solid
footprint and a shared reveal corner. The arcade has separate perpendicular
bays. Indoor maps keep the same walkable corridor through the middle.

The stock player test rendered on Linux with Mesa llvmpipe. It moved the
camera from x = −34 to −10 at y = 130 in 49 half-unit steps. The snapped
camera advances one art pixel every other step. The test checks the 240×135
target and 8× layout and compares overlapping interior depth samples after
the shift, with a tolerance of 0.00001. All 48 comparisons passed. A separate
pixel check on the exported frames found uniform 8×8 blocks throughout all
49 PNGs. Across the clear band between screen rows 112 and 831, the worst
frame-pair mean absolute RGB difference after alignment was under 0.15 on a
0–255 scale. Lighting and vignette can change colour. No edge breakup or
unintended tile seam was observed. These are technical checks and a visual
comparison by the implementer. No new artist or physical display review is
claimed. Use the PNGs for measurements because the movie is compressed.

## Reproduce

The environment and character art sources are [classic.py](classic.py),
the [M17 drawings](../courtyard/draw.py) and the [river exporter](../courtyard/river.py).
The project art team maintains the sheets under the [brief's rights limits](BRIEF.md#sources-responsibilities-and-exports).
The new exports supersede the prototype's placeholder NPCs, bell and terrain.
Sedge, the Warden and audio retain their original sources. The light socket
in `sprites/ember.json`, prefabs, room layouts and evening preset are editable
project data. Tiled's first four bank entries reserve water for the river
palette. Classic uses the remaining 46 grass and paving joins.

Run from the repository root. Pillow is optional for play and is needed to
rebuild art. The tested export used Pillow 13.0.0. Choose new output
directories for each run. Inspect PNGs, tileset and prefab changes before
copying the reviewed export into `games/chapel`. The exporter leaves room
layouts and dialogue alone.

```powershell
python -B art/chapel/classic.py --out build/chapel-art
python -B art/chapel/classic.py --check
python -B art/chapel/test_brief.py
cmake --build --preset windows-mingw-dev --target obskur_render_tests
$env:OBSKUR_CHAPEL_PAN = Join-Path $PWD "build/chapel-pan"
.\build\windows-mingw-dev\bin\obskur_render_tests.exe -tc="*Silent Chapel*"
ffmpeg -framerate 12 -i "$env:OBSKUR_CHAPEL_PAN/%d.png" -c:v libx264 -crf 10 -pix_fmt yuv420p -movflags +faststart build/chapel-pan.mp4
Remove-Item Env:OBSKUR_CHAPEL_PAN
```

The still is frame 24. Only the optional movie step needs FFmpeg. Each run
uses a fresh test profile. Leave golden updates off when comparing frames.
