# Cinder Orchard

An original chapel garden for checking the art pipeline. Move the rider with WASD.
The path rises 16 units above the grass below. The wooden rail is a solid segment.
The other props are scenery. The mount has one pose, and the door has no interior.

From the repository root after configuring the development preset, run

```sh
cmake --build --preset linux-gcc-dev --target obskur_player obskur_cook obskur_render_tests
bin=build/linux-gcc-dev/bin
"$bin/obskur_cook" validate games/courtyard
"$bin/obskur_player" games/courtyard
"$bin/obskur_cook" validate games/courtyard-dusk
"$bin/obskur_player" games/courtyard-dusk --resolution 1280x720
```

## Review plates

The classic views come from the engine's 240×135 target. The dusk studies are
960×540 offline drawings with finer foliage, tack, masonry and window tracery.
They share the same staging. The dusk lighting and contact shadows are painted
guides. The playable dusk project uses the same source drawings with runtime
lighting and shadows. Expect differences in foliage, highlights and atmosphere.

| Lantern behind the fence | Lantern in front |
|---|---|
| ![Classic rear](../../tests/render/goldens/courtyard_behind.png) | ![Classic front](../../tests/render/goldens/courtyard_front.png) |
| ![Dusk rear](dusk_behind.png) | ![Dusk front](dusk_front.png) |

Open each PNG at native size. Check the lantern cap against the rail, its base
against the path, the open space between the horse's legs and the rider's cape
against the garden. Record composition approval against the reviewed commit in
the pull request. Golden updates record a technical baseline only.

## Bell warden review

The render test stages a second encounter in the same courtyard. The regular
player start keeps the original quiet garden. The chapel doorway is the gate
landmark. The new warden stands between the tree and the rider, carrying a
cyan lantern. Its foot is at (141, 177, 16) with a 12,27 sprite pivot at 1×
and 48,108 at 4×. The antlers and staff should remain separate from the
rider's cape and the tree as the camera moves.

| Profile | Noon | Dusk | Motion |
|---|---|---|---|
| Classic | ![Classic day](../../tests/render/goldens/orchard_classic_day.png) | ![Classic dusk](../../tests/render/goldens/orchard_classic_dusk.png) | [Classic pan](classic-pan.mp4) |
| Dense | ![Dense day](../../tests/render/goldens/orchard_dense_day.png) | ![Dense dusk](../../tests/render/goldens/orchard_dense_dusk.png) | [Dense pan](dense-pan.mp4) |

Review the original PNGs at integer zoom for pixel edges. Each clip shows
49 engine frames at 12 fps, moving half a logical unit per frame. Classic
holds alternating frames as it snaps to whole texels. Dense moves two
texels each frame. MP4 compression can soften colours. Use the lossless
frames for diffs. The poses are static and only the camera moves in the
clips. Record composition feedback against the reviewed commit in the PR.

### Reproduce the review

Run from the repository root with a fresh capture directory. FFmpeg is
optional and only needed to encode the preview movies.

```sh
cmake --build --preset linux-gcc-dev --target obskur_render_tests
export OBSKUR_COURTYARD_PAN="$PWD/build/orchard-review"
build/linux-gcc-dev/bin/obskur_render_tests -tc='courtyard review*'
for profile in classic dense
do
  ffmpeg -framerate 12 -i "$OBSKUR_COURTYARD_PAN/$profile/%d.png" \
    -vf scale=960:540:flags=neighbor -c:v libx264 -crf 12 -pix_fmt yuv420p \
    -movflags +faststart "$OBSKUR_COURTYARD_PAN/$profile-pan.mp4"
done
unset OBSKUR_COURTYARD_PAN
```

With the variable unset the same test runs without writing pan frames.
It compares the noon and dusk images, checks snapped camera positions and
picks all three landmarks throughout each pan. It also checks which actor
owns a shared pixel before and after the warden crosses the rider's depth.
The test moves the rider right for six steps and injects two identical hit
events per profile. Damage, death, enemy defeat and quest completion run
through the RPG systems. The test verifies an active quest at 15 HP,
completion at zero and matching final simulation hashes. This exercises
the combat response without weapon targeting or an AI controller.

### Target and open measurements

Use 1280×720 with integer letterboxing and Full quality for the review.
The dense world target is 960×540 and Classic is 240×135. Both retain a
240-unit view. The [M17.4 measurements](../../docs/QUALITY.md) cover the
original garden on a desktop RTX 5080. They exclude the warden and extra
review lights. The gap to the [§19 laptop GPU budget](../../docs/ARCHITECTURE.md#19-performance-budgets-mid-range-laptop-igpu-60-hz)
of 4 ms at 640×360 and the whole-frame target under 8 ms remains unmeasured.

## Camera framing and picking

Both projects set `worldViewWidth` to 240 in `game.json`. This keeps the same
240 projected units across the base view at 240×135, 640×360 and 1280×720.
Use `--resolution WxH` to change the viewport and UI grid. Integer expand can
reveal additional scenery around that view. Use integer letterboxing for a fixed
composition, or fit to fill the available space while preserving aspect ratio.

| Setting | Classic | Dusk |
|---|---|---|
| `artPixelsPerUnit` | 1 (default) | 4 |
| World target at 16:9 before camera margins | 240×135 | 960×540 |
| Rider pivot in texture pixels | 20,34 | 80,136 |
| Rider start in world units | 160,160,16 | 160,160,16 |

Native games can set the same fields in `RenderDesc`. Omit the width (native
zero) to use one art texel per viewport pixel. With both settings omitted the
original one-to-one projection applies. Use positive integers for explicit
settings. Density ranges from 1 to 4 and width times density cannot exceed
4096. The world pass rounds the scaled viewport dimensions to whole texels
and clamps each axis to 1–4096. Extreme aspect ratios at this limit can distort
the view. Fourfold density requires 16 times as many world pixels for the same
framing, plus a scaled terrain copy. Downsampling can hide fine detail.

Keep map coordinates, TMJ cell dimensions, heights, movement and collision in
logical units. Scale the TSJ tile and image dimensions, sprite frames and
pivots with the artwork. Scaling a manifest alone cannot add sprite detail.
Custom pixel effects and authored hit regions need their own unit checks.

For engine code use the world layout and camera from the same rendered frame.
`render::worldToWindow` projects a world point to top-left device pixels.
`render::windowToWorld` reverses the projection on a specified Z plane. A
screen point alone cannot determine elevation. For a visible entity, pass the
mouse pixel centre (pixel index plus 0.5) to `render::windowToFramebuffer`
and pass its result to `Engine::pickEntity`. Both inverse functions return
an empty optional in the bars. For a UI label, convert the projected device
point with `render::windowToTarget` using the UI layout.

## Geometry and colour

- A cell spans 16×16 world units. Its diamond covers 32×16 classic pixels or
  128×64 study pixels. For a world point use `u = x - y` and
  `v = (x + y) / 2 - z` before applying the camera. Multiply both coordinates
  and the art pivot by four for the study. Keep collision, radius and Z in world units.
- Use the foot centre as the anchor, measured from the upper left of the untrimmed
  frame. Keep the lowest contact row stable. Reserve room for a few loose leaves
  below the pivot. The fence uses its first post as the origin of a vertical plane.
- The 16:00 key light comes from the southwest, screen left. Light the metal rim
  and left masonry first. Reserve pale yellow for the blossom tips and arch.
  The warm door light sits at (175,119,28), twelve units over the court.
- Keep the rider's plume separate from the tail and leave a notch between ears.
  Read the tree as a broad fork and the chapel as a pointed arch. Keep the rail
  open between slats so feet and occlusion remain easy to judge.

| Sprite | Classic canvas | Pivot | Shadow radius |
|---|---|---|---|
| Rider | 42×37 | 20,34 | 11 |
| Chapel | 73×66 | 35,53 | 17 |
| Tree | 69×59 | 34,55 | 15 |
| Lantern | 13×19 | 6,17 | 5 |
| Stone | 17×17 | 8,15 | 5 |
| Heather | 25×15 | 12,12 | none |
| Fence | 64×16 | 0,14 | none |

[Source ramps](draw.py) contain five sRGB stops per surface. Work from
shadow through local colour to rim. The middle three stops are listed here.

| Surface | Classic | Dusk |
|---|---|---|
| Stone | 393445 · 625665 · 998082 | 222749 · 464c74 · 827996 |
| Grass | 313934 · 4e583c · 85804a | 142e42 · 285052 · 51816c |
| Timber | 472635 · 814138 · bd7051 | 332138 · 64374c · a85f58 |
| Blossom | ce5f45 · f8983f · ffd66b | eb8170 · ffba7a · ffe8ab |
| Cloth | 5a183b · 982549 · e84d4c | 35255b · 643784 · ab63ae |

## Try a replacement prop

1. Copy `games/courtyard` to a scratch project. Export the prop as an untrimmed
   RGBA8 PNG under `sprites/`. Use straight alpha, nearest sampling, no padding
   and no baked contact shadow. Keep the base centred between the support points.
2. Copy `prefabs/Lantern.json` to `prefabs/Urn.json`. Change `Sprite.image` to
   `../sprites/urn.png`, set the pivot to the support point and set
   `BlobShadow.radius` to the footprint radius. Use the default billboard and
   leave depth bias at zero.
3. In Tiled open `maps/garden.tmj`, select the lantern point on Entities and
   change its class to Urn. Validate and run the copy at (163,193), then at
   (171,201). Both positions have u = −30. The rail lies at x + y = 364.
   The first foot belongs four projected pixels behind the rail, the second
   four in front. The shadow should travel with it. If a sprite floats, fix
   its pivot before touching the map height.
4. For animated sheets, export identical frame rectangles and transparent margins
   on all layers. Albedo uses sRGB RGB and coverage alpha. Optional `@normal`
   stores tangent-space RGB, `@depth` stores 128 plus signed depth offset in red
   and `@emissive` stores emitted colour. The static props here use analytic
   normals, plane depth, a point light and blob shadows.

## Reproduce and test

The [drawing program](draw.py) is the editable source, with fixed per-sprite
random seeds. Python 3.12 and Pillow 13.0.0 were used for export. The game
and C++ tests use the checked-in files without Python dependencies.

```sh
python3 art/courtyard/draw.py --check
build/linux-gcc-dev/bin/obskur_render_tests -tc='courtyard*'
```

Run the drawing program without `--check` to regenerate the ten PNGs in
the classic game and both dusk plates. Export a fresh dense project with
`python3 art/courtyard/draw.py --dusk-project /tmp/new-orchard` and compare
it with `games/courtyard-dusk` before replacing any files. The destination must
be new and outside the classic game. The default export overwrites generated sprites. Keep hand-drawn
imports under new names. A changed size, mode or pixel makes the check fail.
Use `OBSKUR_UPDATE_GOLDENS=1` only for an intentional recapture of the filtered
render test. Inspect both images and rerun the test with the variable unset.
The [test](../../tests/render/courtyard_test.cpp) checks terrain, shadow, light,
the shared rail pixel and both classic frames. It also checks landmark positions,
picks before and after resize, movement hashes and terrain edits across both
projects and all three viewport sizes.

## Local illumination study

| Classic | Dense |
|---|---|
| ![Classic tree and window](../../tests/render/goldens/orchard_glow.png) | ![Dense tree and window](../../tests/render/goldens/orchard_dense_glow.png) |

The two optional prefabs let a map author stage this lighting without
changing the garden's default start. In a copy of the map, replace the
tree at (119, 187) with `EmberTree`. Place `WindowPool` at (187, 144, 16).
Use a lit scene at hour 19, ambient 0.46, sky `#9ba9ff` and zero light
bands. For the existing door lamp set intensity 3, falloff 3 and shadows on.

- `sprites/ember.json` reuses the tree albedo. Its single-frame clip adds
  `tree@emissive.png` for the bright branches. An Aseprite slice named
  `light:canopy` supplies the point light that reaches the trunk, path
  and rider. The pivot puts the source 31 units above the tree's foot.
- `WindowPool` uses a flat light sprite. Only surfaces within one world
  unit above or below the ground pattern receive its colour. Keep the
  footprint on the intended side of a wall. This patterned light only
  checks height, while shadow-enabled point lights trace the heightfield.
- The combined view uses two of 128 visible point or spot lights and
  one of 128 light sprites. This scene fits the dynamic light limits.
  It has no baked fill.

Run `obskur_render_tests -tc='local illumination*'` to toggle all sources
independently, compare the two captures and check the rider behind a
temporary wall. The test inserts the wall for a separate visibility check.
The chapel artwork still has no playable interior.

## Relight the orchard

Use the development player from the repository root. On Windows with MinGW
run the following in PowerShell.

```powershell
cmake --preset windows-mingw-dev
cmake --build --preset windows-mingw-dev --target obskur_player
.\build\windows-mingw-dev\bin\obskur_player.exe games/courtyard-dusk --engine-assets assets
```

1. Press **F1**, open **Environment** and choose **Load preset**.
   Try `daylight.json`, `indoor.json` and `orchard-dusk.json` in turn.
   The indoor study lights the same outdoor set with warm ambient light
   and no sun. The chapel still has no playable interior.
2. Under **Atmosphere**, change **Exposure (EV)** by half a stop. Check that
   the rider, path and gate remain legible. Switch presets to discard the edit.
   Open **Render** for normals, nearness, emissive or light views. Return
   to Final for colour adjustments. Use `games/courtyard` for Classic.
3. For a permanent variant copy a file from `assets/environments/` to a
   fresh name under the project's `environments/` directory. Load the copy
   from the picker and check the displayed path before using **Save preset**.
   Save writes the entire base environment **over the selected file**,
   including a shared preset if you selected one. Invalid files leave
   the old path and settings intact. Set the project's `game.json`
   `environment` field to the copy's virtual path to load it at startup.

The picker lists top-level JSON files from mounted `environments/` folders.
A project file wins over a shared file with the same name. Loading overlays
the named fields on the current environment. All three studies set the same
lighting fields and stop the day cycle. They leave unrelated settings such
as music and rain alone.

### Zone overrides

In Tiled, add a rectangle to an object layer of class `Zones`. For a map in
`maps/`, set the rectangle's `environment` file property to
`../environments/zones/porch.json`, `fade` to 16 and optionally set a float
`exposure` property to override that file's value. Copy the
[porch patch](../../assets/environments/zones/porch.json) into the project
at that relative location for Tiled. The patch warms the sky, lifts exposure
and clears fog without changing the hour. The whole frame blends with the
followed actor's position or the camera centre. This is a lighting transition
as you enter a zone, with no spatial mask on individual pixels.

### Lighting comparison

The render test stages the warden alongside the rider in both profiles.
The player starts without the test actors and effects. The daylight preset
matches both M17 day images exactly. M17 dusk used two extra point lights.
The new dusk study removes those lights. The last row adds the emissive
tree, projected window and a shadowed door lamp to the new dusk study.

| Study | Classic | Dense |
|---|---|---|
| M17 and M18 daylight | ![Classic day](../../tests/render/goldens/orchard_classic_day.png) | ![Dense day](../../tests/render/goldens/orchard_dense_day.png) |
| Indoor | ![Classic indoor](../../tests/render/goldens/lighting_classic_indoor.png) | ![Dense indoor](../../tests/render/goldens/lighting_dense_indoor.png) |
| M17 dusk | ![Classic original](../../tests/render/goldens/orchard_classic_dusk.png) | ![Dense original](../../tests/render/goldens/orchard_dense_dusk.png) |
| M18 dusk | ![Classic dusk](../../tests/render/goldens/lighting_classic_dusk.png) | ![Dense dusk](../../tests/render/goldens/lighting_dense_dusk.png) |
| Porch override at dusk | ![Classic porch](../../tests/render/goldens/lighting_classic_porch.png) | ![Dense porch](../../tests/render/goldens/lighting_dense_porch.png) |
| M18 dusk with local lights | ![Classic lit](../../tests/render/goldens/lighting_classic_lit.png) | ![Dense lit](../../tests/render/goldens/lighting_dense_lit.png) |

| Surface normals | Emissive material | Nearness | Accumulated light |
|---|---|---|---|
| ![Normals](../../tests/render/goldens/lighting_classic_Normals.png) | ![Emission](../../tests/render/goldens/lighting_classic_Emissive.png) | ![Depth](../../tests/render/goldens/lighting_classic_Nearness.png) | ![Light](../../tests/render/goldens/lighting_classic_Light.png) |

### Pass costs

Run `obskur_quality full 640 fresh-report.json` on each revision.
The original M17.4 capture with texture tracking and the M18.4 renderer used
the same Full pan, 640×360 viewport, 960×540 target, Linux GCC development
build and Mesa 25.0.7 llvmpipe. Both reports passed `tests/quality_sweep.py`
verification with the same camera path, state hash and peak requested texture
storage of 44,041,224 bytes. Each column uses 120 GL elapsed samples after 16
warm-up frames. Values are median / P95 in milliseconds.

| Pass | M17 | M18 |
|---|---:|---:|
| G-buffer | 45.341 / 95.216 | 19.957 / 29.136 |
| Shadows | 113.051 / 205.144 | 53.903 / 66.165 |
| Lighting | 25.741 / 67.897 | 11.259 / 16.362 |
| Atmosphere | 20.071 / 63.504 | 9.175 / 12.154 |
| Bloom | 54.428 / 89.601 | 18.078 / 24.068 |
| Resolve | 11.531 / 48.804 | 5.958 / 8.238 |
| All passes | 337.759 / 563.206 | 135.822 / 176.530 |

These separate cloud runs show substantial timing variation even in
unchanged passes. They cannot establish a speedup or predict physical GPU
performance. The benchmark keeps the original scene for comparison and
excludes the extra review props. Keep Full as the default. The
[soft shadow study](../../docs/QUALITY.md) measured 4.56 times the median
shadow cost, so the extra sampling remains opt-in. The experimental
material masks remain offline previews.

## Millrace review

[Millrace](../../games/river) is a playable Classic variation with its own
map. It leaves the earlier Classic and Dense reviews unchanged. Read each
column downwards as the rider approaches the willow, passes behind it
and reaches the chapel. Compare the middle frames for the reveal and
look below the bank for the reflected lanterns and moving water.

| Noon, off | Noon, on |
|---|---|
| ![Noon off](../../tests/render/goldens/river_noon_off.png) | ![Noon on](../../tests/render/goldens/river_noon_on.png) |
| **Dusk, off** | **Dusk, on** |
| ![Dusk off](../../tests/render/goldens/river_dusk_off.png) | ![Dusk on](../../tests/render/goldens/river_dusk_on.png) |

Each strip samples the same scripted traverse at x = 120, 160 and 200,
y = 168, z = 16. The [render test](../../tests/render/river_test.cpp)
holds the camera still and drives the physics body at 60 units per
second for 80 ticks after the initial frame. Off freezes the waterfall,
disables sway, reveal, reflections, ripples, glints, water sky, local
lights, bloom and fog, and retains base illumination and shadows. These
are test comparisons. The playable project starts with the effects on,
the usual WASD controls and a following camera. The river is scenery
with a drop at the bank. This study adds no swimming or current physics.

### Ride around the chapel

Use WASD, including diagonals, then release the keys. The rider keeps
the last heading. Millrace opts into `PlayerControl.turnAnimator`.
With a nonzero move axis, it sets the Animator's nearest screen heading
in 45° increments. The current clip and the four-way gameplay facing
still follow their usual rules. The default is off. The
[mare](../../games/river/sprites/mare.json) and
[Sedge](../../games/river/sprites/mounted.json) use the matching eight-view
[actor pack](../actors/README.md). The original knight and five-view horse
remain available for the lighting references and alignment plate.

Stop in an open area and tap **E** (Interact, west face button on a
controller). Wait for the step down, walk away with WASD, then return.
Stop close to the mare and press **E** again to mount. To call the mare
while on foot, stop and press **2** or click the right stick.
Near a wall or tree the knight may stay mounted or return to
the saddle if the landing becomes blocked. Turn around or ride to a
clear spot and retry. The [pose sheet](../../tests/render/goldens/saddle.png)
shows the four stride frames followed by three steps down and the
standing pose. Read the [saddle contract](../../docs/ARCHITECTURE.md#rider-and-mount)
for clip names, anchors and clearance.

Approach the door, circle to the right, then ride behind the chapel.
The two faces meet at (218, 134) on perpendicular depth planes. The
foundation blocks light. Both faces remain opaque in front and along
either side. Their Tiled boolean `revealCorner` is set on both objects.
This lets them reveal together only when the rider is behind both wall
planes (x < 218 and y < 134). Trees use the trunk's ground position.
The door is closed and the chapel has no playable interior. The trunk
at (174, 191) blocks the horse but leaves the canopy passable.

![Chapel from the front, side and rear approach](../../tests/render/goldens/river_chapel.png)

The **Collision** layer contains five radius-4 trunk outlines and one
36 × 36 chapel footprint. Move those shapes with their scenery in Tiled.
The two chapel faces, foundation and door light are separate objects.
Regenerating with the placement code in `river.py` rebuilds all six
collision outlines alongside the scenery.

### Extend the path on Windows

Run PowerShell at the repository root. Check that
`Test-Path .\games\river\game.json` returns True first. If you are
reviewing PR #147 before merge, run `git fetch origin`,
`git switch codex/m20-5-environment-review` and
`git pull --ff-only origin codex/m20-5-environment-review` before building.
Close the old player first. Keep any local edits safe if Git reports a conflict.

```powershell
cmake --preset windows-mingw-dev
cmake --build --preset windows-mingw-dev --target obskur_player
.\build\windows-mingw-dev\bin\obskur_player.exe games/river --engine-assets assets --resolution 1280x720
```

1. In F1 → Environment → Load preset switch between
   `river-daylight.json` and `river-orchard-dusk.json`. Check the rider
   under the tree and the light on the water against the strips above.
2. In F1 → World choose floor **0** and check **Geometry**. Choose
   **Height / slope**, tile **3** from `maps/heights.tsj` (level 1,
   terrain 1), and **Cells** **2 × 1**. Hover over the plan until the
   tooltip reads **Cell 14, 10**, then click once. The plan is top-down.
3. Hover over (15, 10) to check terrain 1. Both (15, 9) and (16, 9)
   should still say **Top tile automatic**. Use **Play spawn** to
   inspect the two new paving stones just beyond the chapel. The grass
   gets a broken stone edge and corner without any Ground painting.
   Stop the preview and choose **Undo** to leave the original unchanged.
   Skip Save for this review.

### Editable sources

- [river.tmj](../../games/river/maps/river.tmj) contains the live Height
  and Entities layers. Use tile 2 to restore grass. Tile 1 lowers the
  ground to river level. The terrain seed is 205.
- [bank.tsj](../../games/river/maps/bank.tsj) and its PNG supply four
  reflective water tops and all 46 legal nonempty grass-to-path edge
  and corner patterns. The ordinary grass, paving and cliff art comes
  from [draw.py](draw.py). A change in elevation breaks blending.
- [river.py](river.py) draws the green willow, water, transitions and
  six 100 ms waterfall frames. It also lays out the original study.
  With Pillow installed, run `python art/courtyard/river.py millrace-copy`
  to generate a fresh project in a **new** directory. Merge art changes
  selectively to preserve edits to the live map.
- [Prefabs](../../games/river/prefabs) control the willow's two-pixel
  sway, the rider's 31-unit reveal radius, lantern reflections and
  light sources. [Presets](../../games/river/environments) set wind
  (7, 1), gust amplitude 0.65, one-pixel ripples and reflection strength
  0.83. Waterfall placement is independent of terrain painting.

## Accessibility review

These 960×540 captures use the orchard dusk preset, German interface font,
3× interface scale and a four-pixel safe margin. The render test adds an
EmberTree and a warm point light in the foreground to put the caption over
the brightest branches. This staging is local to the test.

| Profile | Docked NPC line | Focus on the numbered slots toggle |
| --- | --- | --- |
| Classic | [Caption](accessibility/classic-captions.png) | [Focus](accessibility/classic-focus.png) |
| Dense | [Caption](accessibility/dense-captions.png) | [Focus](accessibility/dense-focus.png) |

In both frames the caption uses a solid black background. The light stays
visible around it. The selected row has a gold outline and blue fill,
and the checkbox has a separate filled or empty centre. The German label
“Fähigkeiten nummerieren” fits beside the checkbox. The
[240×135 reference](../../tests/render/goldens/interface_accessibility_de.png)
also shows the narrow interface with subtitles focused.

To reproduce from the repository root in PowerShell, after building the
render tests, run

```powershell
$env:OBSKUR_ACCESSIBILITY_REVIEW = Join-Path $PWD 'build/accessibility'
try {
    .\build\windows-mingw-dev\bin\obskur_render_tests.exe --test-case="accessibility review*"
} finally {
    Remove-Item Env:\OBSKUR_ACCESSIBILITY_REVIEW
}
```

The full frames were reviewed using Linux software rendering. The automated
comparisons use the UI layer to isolate text, focus and layout from graphics
driver differences. The sample walkthrough uses injected SDL button and key
events. Physical controller ergonomics and assistive technology compatibility
remain unverified.
