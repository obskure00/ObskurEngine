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
