# Build a readable world

[Guide](../ENGINE_GUIDE.md) · [Gameplay](gameplay.md) · [Next — authoring](authoring.md)

## Start with the space under the art

In [projection.hpp](../../engine/src/core/projection.hpp) a foot at
`(x,y,z)` lands at `(x − y, (x + y)/2 − z)` before camera translation.
For the first Willow Fen lamp, `(72,104,0)` projects to `(−32,88)`.
The second at `(120,104,0)` projects to `(16,112)`. The difference is
48 pixels right and 24 down in the base projection. Elevating the second
lamp by 16 moves its drawn position up 16 without changing its ground cell.

The point `(73,105,1)` projects to the same place as the first lamp.
Which is visible? Nearness is `x + y + z`. The second point on the ray
has nearness 179 compared with 176, so it is closer. A surface carries
a **plane** giving nearness at each projected point. This lets different
pixels of a long wall pass in front of and behind an actor. Sorting whole
images by the bottom of their rectangles would lose that information.

Use these four decisions when placing a building.

1. **Footprint.** Define the solid area independently of transparent image
   margins. Use the map geometry and collision tools to give walls, trunks
   and stairs physical meaning. The [physics world](../../engine/src/sim/physics/physics_world.cpp)
   uses Box2D for horizontal motion. The scene adds vertical spans,
   surfaces and ledge rules. A painted tree alone cannot block an actor.
2. **Surface.** Use flat surfaces for ground, a billboard for a compact
   upright prop and separate east and south faces for a corner. Use a
   segment for an extended fence. Inspect [block props](../../engine/src/render/block_prop.hpp)
   and the [terrain builder](../../engine/src/sim/world/terrain_geometry.cpp).
   Align each foot pivot to the ground contact point.
3. **Occlusion.** Place `RevealFocus` on the actor that should stay visible.
   [Extraction](../../engine/src/render/extract.cpp) tests the actor's
   position against the occluding surface. `RevealCorner` ties adjoining
   faces to their common corner. A building should remain opaque when the
   hero stands in front. A roof cutaway is a visibility decision separate
   from collision and navigation.
4. **Test the route.** Approach from both sides, cross a corner and walk
   under a canopy. Test the same doorway on foot and on a horse. Check
   overlap with an elevated surface and look for the shadow at the feet.
   The [Millrace exercise](../../art/courtyard/README.md#ride-around-the-chapel)
   is a useful control.

## Follow a pixel

The [application pipeline](../../engine/src/app/engine.cpp) names each
pass and its inputs. Follow `Engine::buildPipeline` for order,
[the pipeline](../../engine/src/render/pipeline.hpp) for execution,
and [G-buffer code](../../engine/src/render/gbuffer.cpp) for shader details.

| Stage | What flows through it | Try this when the image is wrong |
|---|---|---|
| Extraction and [quad batching](../../engine/src/render/quad_batcher.cpp) | Scene components become a render list. Each [48-byte instance](../../engine/src/render/quad.hpp) carries a rectangle, UVs, page, plane, tint and packed controls. | Inspect pivot, page, clip, surface and camera before changing lighting. |
| G-buffer | A stores surface colour and material information. N and E supply surface and emissive information. Depth resolves occlusion. | If a lamp vanishes in the source view, check coverage and placement. |
| Heightfield and shadows | H describes world heights. S carries shadowing. | Look for an incorrect terrain height, missing caster or an effect disabled by quality. |
| Lighting and light sprites | The lighting pass combines geometry, depth, shadowing and light sources into L. Light sprites contribute to L. | A glowing object may need an actual light to brighten neighbouring stones. |
| Composite, reflections and translucency | Composite produces colour C. Reflections use water coverage. Translucency reads depth. | Verify the water tile property and the reflected object's flag. Check occlusion from both sides. |
| Atmosphere, bloom, debug view and resolve | Fog, shafts, bloom and grading affect the image before the target is presented. Debug views can replace it. | Disable one effect at a time. Return to the final view before comparing screenshots. |

The [camera](../../engine/src/render/camera.hpp), [output scaling](../../engine/src/render/output_scale.hpp)
and [picking](../../engine/src/render/pick.hpp) have to agree. A window
coordinate, a framebuffer pixel, a world point and a UI position can all
describe the same click with different numbers. Convert through the
displayed viewport and account for letterboxing. A raw OS mouse coordinate
is insufficient for a projectile target.

## Classic and Painterly

[Classic Chapel](../../games/chapel/game.json) has a 240×135 base and
a world view width of 240. A 1280×720 window can contain a 5× integer
image with spare pixels. `--resolution` overrides the render target.
`worldViewWidth` controls how much of the world fits across the base
viewport. `artPixelsPerUnit` describes authored texel density. Pivots are
in texels. Changing only the target size cannot manufacture more detail
in existing art.

Use [the Painterly staging script](../../art/chapel/painterly.py) to
compare a higher-density version with the same gameplay. The
[Chapel walkthrough](../../games/chapel/README.md) gives the commands.
Compare the same door, the same actor's feet and the same camera target.
If the image is sharper but the click misses, inspect the coordinate
conversion. If contact points drift with animation, inspect pivots.

### Sprite and material workflow

1. Keep an editable Aseprite source and export the runtime JSON and PNGs.
   For a working example, inspect [Sedge](../../art/actors/README.md).
   Give every direction a deliberate pose. Check a stopped frame, start,
   turn, strike and recovery. A rear pose can hide the far arm completely.
   Mirror only where it preserves anatomy and equipment ownership.
2. Read the [sprite sheet](../../engine/src/sim/anim/sprite_sheet.hpp),
   [graph](../../engine/src/sim/anim/graph.hpp) and [composition](../../engine/src/sim/anim/composition.hpp)
   contracts before changing tags. Direction and action select a clip.
   Animation events can mark contacts. Layered equipment must follow the
   same pose and grip. Check every direction, including diagonal and south.
3. Align albedo with optional `@normal`, `@depth`, `@emissive`,
   `@occlusion`, `@roughness` and `@specular` layers. Preserve the same
   frame grid. Use an untrimmed, unrotated export for the material study.
   The [channel reference](../../art/materials/README.md#authoring)
   specifies defaults. Compare a moving light before adjusting the game's
   ambient illumination.
4. The [atlas packer](../../engine/src/render/atlas_packer.cpp) reserves
   texel rectangles on pages. A full sheet may be larger than one page.
   Check the [frame and equipment limits](../ATLAS_LIMITS.md) and the
   texture inspection view. A growing page count across repeated trips to
   the same room suggests a lifetime issue. A large initial allocation
   alone does not establish a leak.
5. For mounts, [Saddle](../../engine/src/sim/anim/saddle.hpp) coordinates
   rider and horse animation. [Game mount logic](../../engine/src/app/engine_mounts.cpp)
   handles standing room, parking and remounting. The isolated actor
   preview removes `PersonalMount` deliberately. Use `games/river` to
   dismount, walk away, return or summon the horse.

## Lighting, effects and audio

Start with [Cinder Orchard](../../art/courtyard/README.md#relight-the-orchard).
Use daylight and indoor settings before tuning orchard dusk. Set broad
ambient colour first, then local lights, shadow contact, emissive accents
and finally bloom and exposure. Check character readability while panning.
The [quality guide](../QUALITY.md) separates the cost of soft contacts,
traced shadows, bloom and fog. A lower tier can disable an effect even
when the environment enables it. Compare `full` with `low` on exactly the
same composition before editing source art.

[Weather and wind](../../engine/src/sim/fx) and [particles](../../engine/src/sim/particles)
supply movement outside the characters. Tune density against the actor's
outline. Use environmental zones for local transitions and verify that
re-entering an area restores the intended mood.

[AudioSource](../../engine/src/sim/scene/audio_source.hpp) describes a
sound, its bus, volume, pitch, spatial falloff and playback state. An
asset ID refers to encoded sound bytes. The [audio engine](../../engine/src/audio/audio_engine.cpp)
keeps a voice, decoder and bytes alive together. The owner pumps a command
queue. Device mixing can proceed separately. A full queue can drop commands,
so do not use sound completion as a quest condition. [Soundscape](../../engine/src/audio/soundscape.cpp)
blends music and ambient beds. Use music, ambience, SFX and UI buses
separately. Test silent play as well as headphones. A muted process or
a headless mixer cannot establish real device latency or perceptual balance.

## HUD and accessibility

HUD layout has a separate scale from the world. The [layout model](../../engine/src/ui/hud_layout.hpp)
defines placement. [Live bindings](../../engine/src/app/live_hud.cpp) feed
game values into it. [UI drawing](../../engine/src/render/ui_renderer.hpp)
turns the game UI into pixels independently of the development overlay.
Anchor bars to a safe corner, test a longer translated objective and
change the active character while a cooldown is running. Check an empty
slot, full bag and keyboard-only navigation. Repeat at a different window
size. Test high contrast, numbered slots, subtitles and reduced motion in
[the accessibility exercise](../../art/courtyard/README.md#accessibility-review).
A hidden threat indicator or unreachable focused button is a gameplay bug
even when the scene renders correctly.
