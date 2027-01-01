# ObskurEngine: Step-by-step roadmap

**Status** · M0–M15 form the original baseline through [PR #120](https://github.com/obskure00/ObskurEngine/pull/120). The [production roadmap](#production-roadmap) records progress step by step below. The six original release steps remain last, in M28.

**Scope** · M0–M8 establish the 2:1 isometric renderer and simulation. M9–M15 add the game layer, RPG systems, tools and a playable sample. M16–M27 focus on building a complete RPG through the public tools. M28 qualifies the finished engine and games for release.

## How to use this plan

- Steps run strictly in order. Each one starts from the previous step's merged `main`.
- A step is **done** when its PR is merged and CI passes on Windows and Linux. The macOS presets remain available for local builds.
- The last step of every milestone also delivers that milestone's demo and checks its §22 acceptance criterion.
- Each step pins any new third-party library it is the first to need, in `cmake/Dependencies.cmake`, at the version in §5.1.
- Each step adds its debug panel to the ImGui overlay when it has state worth seeing (§22: "every milestone adds its debug panels").
- If a step turns out to need an architecture change, that change goes into `ARCHITECTURE.md` with a decision-log entry (§25) in the same PR.

Legend: ✅ done · ▶ next · (blank) not started

---

## M0 · Foundations

Acceptance (§22): builds on Windows, macOS and Linux; one unit test and one golden test pass in CI.

### ✅ M0.1 Build scaffold
- **Goal:** CMake 3.28 + Ninja presets, pinned SDL3 / GLM / EnTT / Box2D, committed glad GL 3.3 loader, module targets per §6.3, SDL main callbacks, `sandbox` window that clears, CI on four presets with a Linux Xvfb smoke run.
- **Depends on:** nothing.
- **Done:** PR #2, merged; all four CI jobs green on `main`.

### ✅ M0.2 Dev tooling and presets
- **Goal:** `dev` (release + editor) and `asan` presets, `cmake/Sanitizers.cmake`, `.clang-format`, `.clang-tidy`, `.gitattributes` (§18.1, §21).
- **Depends on:** M0.1.
- **Done when:** CI runs a Linux ASan + UBSan build and a clang-format check, both green.
- **Done:** PR #5; all CI jobs green.

### ✅ M0.3 Unit-test harness
- **Goal:** pin doctest; add the headless `obskur_tests` target linking only `obskur_sim`; wire CTest; CI runs the tests on all three operating systems (§18.2).
- **Depends on:** M0.1.
- **Done when:** a first real test (for example, `PhysicsWorld` creation and unit scale) passes in CI on all three operating systems.
- **Done:** PR #6; `PhysicsWorld` tests (creation, 16 units per metre, zero xy gravity, stepping, several worlds) pass through CTest on Windows, macOS and Linux, and under ASan + UBSan.

### ✅ M0.4 Fixed-step loop
- **Goal:** `Loop::tick` with the accumulator, 250 ms clamp, 1/60 s step, `timeScale`, interpolation `alpha`, and `Engine::step(n)` (§7.1).
- **Depends on:** M0.3.
- **Done when:** unit tests with a fake clock cover step counts, the clamp and alpha; the sandbox runs on the loop.
- **Done:** PR #7; `Loop` (core) with a `ManualClock` covers step counts, the 250 ms clamp, alpha, `timeScale` and `Loop::step(n)` in 13 unit tests; the sandbox runs through `Engine::tick`, and CI smoke-runs `Engine::step(120)` (`sandbox --steps 120`) on Linux and under ASan + UBSan.

### ✅ M0.5 Golden-image test harness
- **Goal:** pin stb (`stb_image`, `stb_image_write`); add `obskur_render_tests`: hidden window, `Engine::step(n)`, read back the framebuffer, compare against a committed PNG with a per-channel tolerance, an "update goldens" switch, and a diff image uploaded as a CI artifact on failure. Runs on Linux CI under Xvfb + llvmpipe (§18.2).
- **Depends on:** M0.3, M0.4.
- **Done when:** one golden test (the clear colour plus one solid rectangle) passes in CI, and a deliberately broken run fails with a readable diff.
- **Done:** PR #8; `obskur_render_tests` (hidden 320×180 window, `Engine::step(n)`, CTest label `render`, `<preset>-render` test presets) passes the `clear_and_rect` golden (tolerance 1) and a `step(n)` determinism test on Linux GCC, Clang and ASan + UBSan under Xvfb + llvmpipe. A deliberately broken run (rectangle moved 1 px) failed in CI with the pixel count, first differing pixel and the actual/expected/diff PNGs uploaded as artifacts. `OBSKUR_UPDATE_GOLDENS=1` regenerates goldens.

### ✅ M0.6 ImGui overlay
- **Goal:** pin Dear ImGui (docking); add `obskur_editor` behind `OBSKUR_EDITOR` with the SDL3 + OpenGL3 backends; F1 toggles an overlay with FPS, a frame-time graph and fixed steps per frame (§17, D10).
- **Depends on:** M0.2 (dev preset), M0.4.
- **Done when:** the `dev` preset shows the overlay; release builds contain no ImGui symbols; CI builds the `dev` preset. **M0 acceptance met.**
- **Done:** PR #9; Dear ImGui `v1.93.1-docking` is fetched only with `OBSKUR_EDITOR` and built as `obskur_imgui` (SDL3 backend, OpenGL3 backend on the engine's glad loader). `obskur_editor` holds the F1 `DebugOverlay`: FPS, frame-time graph, fixed steps per frame, total steps, time scale and alpha, over an empty passthrough dockspace for later panels. Frame history lives in `core` (`FrameStats`, 6 unit tests). Render tests show the overlay draws in the top-left corner and leaves the frame bit-identical once hidden. CI builds and tests `dev` on Linux, macOS and Windows, smoke-runs the overlay on Linux and under ASan + UBSan (now built with the editor), and fails if a release executable mentions ImGui. M0 acceptance (builds on three operating systems, unit and golden tests in CI) is met.

---

## M1 · Pixel-perfect 2D

Acceptance (§22): texel-integrity test; 10k sprites in ≤ 3 draw calls.

### ✅ M1.1 gfx RAII layer
- **Goal:** RAII handles for buffers, VAOs, textures, framebuffers and programs; a GL state cache; `KHR_debug` labels and message callback; the shader preprocessor (`#include`, variant `#define`s, `330 core` preamble) (§6.4 `gfx`).
- **Depends on:** M0.5.
- **Done when:** preprocessor unit tests pass headless; the sandbox clear uses the new layer; no raw GL calls remain outside `gfx/`.
- **Done:** PR #10; move-only `gfx::Handle`s own every GL object (`Buffer`, `VertexArray`, `Texture`, `Framebuffer`, `Program`, with live counts per kind), and deleting an object drops it from the `gfx::state` cache, which skips redundant binds and fixed-function changes and is invalidated after ImGui draws. In editor and Debug builds (`OBSKUR_GL_DEBUG`) a debug context gets the `KHR_debug` callback, object labels and debug groups; macOS and release builds skip them. The GL-free shader preprocessor (`#version 330 core` or `300 es` preamble, stage and variant defines, root-relative `#include` with `#pragma once`, cycle errors, `#line` mapping to file names) builds as `obskur_shader_preprocessor` and has 12 headless unit tests. Six render tests cover handle lifetimes, an offscreen target drawn by a preprocessed program and its variant, compile errors naming files, the state cache, debug output and labels, and error-free engine frames with the overlay. The engine's clear and rectangles go through the new layer, the overlay shows GL object counts, state changes and `KHR_debug` errors, and CI fails on GL headers or `gl*` calls outside `engine/src/gfx/`.

### ✅ M1.2 Low-resolution target and upscale
- **Goal:** the 640×360 render target and the upscale pass with `integer-letterbox`, `integer-expand` (default) and `fit` with sharp-bilinear; high-DPI via `SDL_GetWindowSizeInPixels` (§9.12).
- **Depends on:** M1.1.
- **Done when:** the scale calculation is a pure function with unit tests for all modes; goldens read the target *before* upscale.
- **Done:** PR #11; the game frame renders into a low-resolution target (`RenderDesc::resolution`, default 640×360) and pass 11 upscales it to the window's device pixels from `SDL_GetWindowSizeInPixels`. `render::computeOutputLayout` (GL-free, in `obskur_render_policy`) gives the target size, integer and exact scale and the destination rectangle for `integer-letterbox`, `integer-expand` (default; grows the target to `ceil(window / s)` up to 4096) and `fit`, plus `windowToTarget` for picking; 8 headless unit tests cover every mode, high-DPI sizes, windows smaller than the target, minimised windows and a sweep of invariants. The upscale shader copies texels with integer `texelFetch` maths at integer scales and uses sharp-bilinear for `fit`, so the target stays `GL_NEAREST`. Goldens now read `Engine::lastTarget()` before the upscale: `clear_and_rect` passes unchanged in a window twice its size in all three modes, render tests check that letterbox and expand are exact texel copies of the target (bars, crop and runtime mode switches included), and the new `upscale_fit` golden checks that every texel centre is exact. `--scale-mode` and an overlay selector switch modes; the overlay shows target, window, scale and destination. CI smoke-runs each mode on Linux and under ASan + UBSan.

### ✅ M1.3 Atlas pages and packing
- **Goal:** `2048×2048` texture-array pages, `stb_rect_pack` skyline packing, 1 px extrusion, `GL_NEAREST` only, and the per-page CPU alpha bitmask that picking will use later (§9.4).
- **Depends on:** M1.1.
- **Done when:** packing unit tests pass; a golden shows packed images sampled back exactly.
- **Done:** PR #12; `render::AtlasPacker` (GL-free, in `obskur_render_policy`) packs images onto 2048×2048 pages with `stb_rect_pack` skyline, leaving 1 px of padding around every region, fills earlier pages before opening new ones, packs batches sorted by height, and refuses empty or oversized images. A stable sort replaces stb's `qsort`, so equal sizes pack the same way on every C library. `extrudeImage` repeats edge texels into the padding, and `render::AlphaMask` keeps one bit per page texel (alpha > 0) for CPU picking. 9 headless unit tests cover padding, page overflow, size limits, determinism, extrusion and the mask. `gfx::TextureArray` adds `GL_TEXTURE_2D_ARRAY` with `glTexSubImage3D` uploads, layer read-back and growth by GPU blits; `render::Atlas` uploads extruded regions into RGBA8 `GL_NEAREST` layers (doubling the layer count as pages open), keeps the masks and re-packs hot-reloaded images into their own region when they fit. Engine `debugSprites` draw atlas regions with an integer `texelFetch` blit until the batcher (M1.4). Render tests check uploads, extrusion, masks, layer growth and in-place replacement texel by texel, and the `atlas_sampled` golden draws 24 images from several pages into the target and matches a CPU composite exactly (tolerance 0). The overlay shows atlas pages, images, fill and memory.

### ✅ M1.4 Instanced quad batcher
- **Goal:** the universal `QuadInstance` (§9.3) with integer `rect`, flip bits, tint; a render list with persistent grow-only instance buffers; batching by page.
- **Depends on:** M1.2, M1.3.
- **Done when:** the texel-integrity golden (random placements reproduce source texels exactly) passes, and a 10k-sprite scene reports ≤ 3 draw calls.
- **Done:** PR #13; `render::QuadInstance` (GL-free, in `obskur_render_policy`) is the §9.3 layout at 44 tightly packed bytes: int16 `rect`, uint16 `uv` with the flip bits in bit 15 of its width and height, `page`, nearness `plane`, RGBA8 `tint` (red in the low byte) and the flag and animation fields later milestones fill in. `render::RenderList` is the quad bucket: it keeps submission order (painter's order until depth arrives in M2) and forms one batch per run of quads that read the same texture array. Pages are texture-array layers read per instance, so quads on different pages share a draw; that is what "batching by page" comes to with array pages. `clear()` keeps its storage. `render::QuadBatcher` uploads the list into one persistent, grow-only instance buffer (orphaned each frame, grown to the next power of two) and draws each batch with one instanced four-vertex strip; integer attributes place the rect unscaled and the fragment shader picks texels with integer maths and `texelFetch`, applying the flips and the tint. It replaces the M1.3 atlas blit: engine debug sprites now carry flip and tint, are culled against the target and drawn through the batcher, and `gfx` counts draw calls. 7 headless unit tests cover the layout, flips, tints, culling, batching and storage reuse. The `texel_integrity` golden draws 400 sprites from several pages at random positions (partly and fully off-target) with random flips and matches a CPU composite exactly (tolerance 0) in 1 draw call; a 10k-sprite scene over several pages draws in 1 draw call and matches its CPU composite exactly; tints match within 1; and the instance buffer grows once and is reused for smaller and equal frames. The overlay shows sprites, culled sprites, quads, draw calls and the instance buffer.

### ✅ M1.5 Camera
- **Goal:** `pixel` and `smooth` camera modes, the (W+2)×(H+2) smooth target with the fractional offset applied in upscale, and the world-anchored dither origin uniform (§4.7).
- **Depends on:** M1.4.
- **Done when:** unit tests cover snapping; goldens cover both modes at fractional camera positions.
- **Done:** PR #14; `render::snapCamera` (GL-free, in `obskur_render_policy`) turns the camera position (the world point at the view's top-left corner, world pixels, y down) into a `CameraView`: the world pixel at framebuffer (0, 0), the framebuffer size, the margin, `frac(cam)` and the world-anchored dither origin (`origin mod 8`, which keeps the pattern index of every world pixel fixed as the camera moves). `pixel` (default) rounds half up to whole pixels; `smooth` renders a (W+2)×(H+2) framebuffer at `floor(cam) − 1`. The upscale pass skips the margin and applies `frac(cam)`: integer scales round the shift to whole window pixels, so the copy stays exact and scrolls one window pixel at a time, and `fit` shifts by the exact amount through sharp-bilinear. `RenderDesc::cameraMode`, `--camera-mode`, `Engine::camera()` and `Engine::cameraView()` select and report it; debug rectangles and sprites now live in world pixels. 6 headless unit tests cover rounding (negative positions included), floor and fraction, the margin, the upscale shift and the dither anchoring. The `camera_pixel` golden reads the target at (−37.4, −12.6) and the `camera_smooth` golden reads the 2× window at (−37.5, −12.25); both also match CPU references exactly (the smooth one through a CPU upscale with the shift). Render tests show that both modes give the same window at whole positions, that a 4× smooth camera moves one window pixel per quarter texel, and that `fit` and `integer-expand` work with the margin. CI smoke-runs the smooth camera on Linux and under ASan + UBSan. The overlay shows the camera, its snapped origin and fraction, and a mode selector.

### ✅ M1.6 Placeholder art and M1 demo
- **Goal:** first `obskur_devart`: generated tiles and a 4-direction character as PNG + JSON from a curated palette (§13.3); `demo_m1` scrolls a 10k-sprite field.
- **Depends on:** M1.5.
- **Done when:** devart output is reproducible (same seed, same bytes); `demo_m1` runs on all three operating systems. **M1 acceptance met.**
- **Done:** PR #15; `obskur_devart` (`tools/devart/`, a GL-free generator library plus a CLI with `--seed`, `--out` and `--check`) draws a 12-tile set (grass, flowers, dirt, cobbles, water) and a 16×24 character with 4 walk frames in 4 directions (right mirrors left, outlined, pivot at the feet) from a curated 31-colour palette, and writes `tiles.png`/`.json`, `character.png`/`.json` and `palette.hex`. It uses only integer maths and a PCG32 generator, so the bytes depend only on the seed; `assets/devart/` is seed 1's output. 7 unit tests cover same-seed bytes, different seeds, palette closure, the tile and frame layout, the JSON, and that the committed files regenerate byte for byte; CI also runs `obskur_devart --check assets/devart` on every job, so Windows, macOS and Linux all reproduce the same bytes. The `devart` golden draws every tile and all 16 character frames through the atlas and the batcher and matches the source texels exactly. `demo_m1` (`apps/demos/demo_m1/`) builds a 120×80-tile field and 400 walking, animated characters (10,000 sprites) and scrolls the camera along a loop; `AppDesc::start` gives games the engine before the first frame, and the log reports the last frame's sprites, quads and draw calls. It builds on all three operating systems; CI runs it in both camera modes on Linux, under ASan + UBSan, and on macOS, and checks 10,000 sprites in 1 draw call. **M1 acceptance met:** the texel-integrity golden passes (M1.4) and 10k sprites draw in 1 draw call, within the budget of 3.

---

## M2 · Isometric projection and depth

Acceptance (§22): the §4.5 worked-example scenes pass as goldens.

### ✅ M2.1 Projection and nearness maths
- **Goal:** `core` functions for the 2:1 isometric projection, nearness planes (flat, south and east uprights, billboard, general), the depth mapping, world-position reconstruction and the snapping rule (`x − y` and `(x + y)/2 − z` each rounded once), plus the matching GLSL include (§4.2–4.4, §4.7).
- **Depends on:** M0.3.
- **Done when:** unit tests reproduce every number in the §4.5 worked example, and reconstruct positions round-trip.
- **Done:** PR #16 (oblique 3/4, v0.3), reworked for 2:1 isometric (v0.4) in PR #21. `core/projection.hpp` (GL-free, in `obskur_core`) has `project` (`x − y, (x + y)/2 − z`), `nearness` (`x + y + z`), `NearnessPlane` with `flatPlane`, `southFacePlane`, `eastFacePlane`, `billboardPlane` and `planeThrough` (three world points, solved in double; edge-on surfaces give none), `snapToPixel` (half up, each screen coordinate rounded once), `billboardPlaneAtFoot` (plane from the snapped base row, tying the floor at the foot), `kUprightBias` (ε = 0.5), `depthRange`/`depthFromNearness`/`nearnessFromDepth` (§4.3, with a 16-unit pad) and `reconstructWorld` (§4.4). Planes are stored over projected world coordinates, so they do not depend on the camera (decision-log entry). `core/projection_glsl.hpp` is the matching include, served as `core/projection.glsl`. 10 headless unit tests reproduce every number of the §4.5 worked example and the proof-sketch cases (depth sort along x + y, standing on a floor, platform in front and behind), check snapping, slanted planes, depth monotonicity and 24-bit resolution, and round-trip 500 reconstructions over flat, south, east, billboard and slanted surfaces with a moving camera; the include preprocesses for GL 3.3 and GLES 3.0. A render test runs the include's functions on the GPU for every pixel of a 64×48 target and matches the C++ results.

### ✅ M2.2 Depth in the sprite pipeline
- **Goal:** depth texture on the low-res target, per-instance nearness planes, `GL_LEQUAL`, upright (south, east, billboard) and flat surface kinds, the ε = 0.5 foot bias, stable tie order, `depthBias` and the `overlay` layer (§4.3, §4.6, §4.7).
- **Depends on:** M1.4, M2.1.
- **Done when:** goldens of the §4.5 cases built from hand-placed quads pass (hero vs the block's two faces, hero on the block, hero behind the block, hero behind the pillar).
- **Done:** PR #18 (oblique), reworked for isometric in PR #21; the low-resolution target has a 24-bit depth texture, cleared to 1 each frame. The depth range comes from the camera origin, the framebuffer height and `RenderDesc::heightRange` (zMin, zMax; default −64 to 512). The quad batcher reads each instance's nearness plane. Its fragment shader evaluates the plane at the pixel centre through `core/projection.glsl` and writes `gl_FragDepth`, so equal planes tie bit for bit and the later submission wins under `GL_LEQUAL`, which is the stable tie order (decision-log entry). `render::SurfaceKind` (flat, upright, plane) lives in the low bits of `flags`. `setNearness` adds ε = 0.5 to uprights and `depthBias` to any quad. `RenderList` has an opaque and an `overlay` bucket, and overlay quads draw after every opaque with the depth test on and depth writes off. `billboardSpritePos` puts a sprite's pivot texel just above its snapped foot point, so its feet are never cut by the floor it stands on. `DebugSprite` carries the plane, kind, `depthBias` and layer, and `billboardSprite`, `flatSprite`, `southFaceSprite` and `eastFaceSprite` build them. Old sprites keep a zero plane and so keep painter's order, and every earlier golden is unchanged. `Engine::lastTargetDepth()` and `depthRange()` expose the depth buffer, read through the new `gfx::readDepth`. 3 new unit tests cover the plane biases, the kind bits, sprite placement and the layer buckets. The `depth_worked_example` golden builds the §4.5 scene from hand-placed quads (hero in front of the block's south and east faces, hero on the block, hero behind it, hero behind the pillar), submitted characters first and ground last, and matches a CPU depth-buffer reference exactly. A render test reconstructs the block top, both faces and the ground from the depth buffer (§4.4), and another covers tie order in both submission orders, `depthBias` and the overlay layer against the CPU reference. The overlay shows overlay quads and the depth range.

### ✅ M2.3 Height grid and chunk geometry
- **Goal:** the runtime `TileMap` model in `sim/world` (floors, height, shape, terrain), 32×32 chunks, generated diamond tops and south and east cliff faces with left/middle/right edge selection, static per-chunk instance buffers (§10.1, §10.2, §10.4).
- **Depends on:** M2.2.
- **Done when:** terrain-to-geometry unit tests pass headless; a golden of a two-level code-built map passes.
- **Done:** PR #22 (an oblique draft, PR #19, was closed for the switch to isometric). `world::TileMap` (`sim/world`, headless) holds the tile size T, level height L, size, chunk size (32) and stacked floors of per-cell level (255 = hole), `CellShape` and terrain. Reads outside the map return holes. It also gives the chunk partition: `chunkCount`, `chunkOf`, and each chunk's first cell and cell count. `world::buildChunkGeometry` turns one chunk into `TerrainQuad`s from the height grid alone (§10.2). Each cell gets a flat 2T×T diamond top at z = level·L, placed at ((cx − cy − 1)·T, (cx + cy)·T/2 − z). Its tile comes from a `TerrainStyle` table by terrain type, with a stable per-cell hash to pick between variants. Where the south neighbour is lower, it adds one south-facing upright per level at y = (cy+1)·T; where the east neighbour is lower, one east-facing upright per level at x = (cx+1)·T. Each face row is a T×(T/2 + L) parallelogram tile from separate south and east cliff sets. A hole or the map's edge counts as level 0. Each face row picks the left, middle, right or single cliff tile from whether the neighbours along the face (west and east for a south face, south and north for an east face, in screen order) have a face on the same row. North and west edges produce no geometry. Neighbours are read across chunk borders, so chunks join without seams. Each chunk also records its projected bounds. Ramps and stairs are drawn as full tops until M2.4. `render::appendTerrainQuads` (GL-free) turns them into `QuadInstance`s relative to the chunk's anchor, so rects stay within int16 on any map size. `render::Terrain` keeps one static instance buffer per chunk (`QuadBatcher::createStatic`/`drawStatic`; the quad shader gains a per-draw rect offset). It culls chunks against the view, draws each visible one in a single instanced draw before the sprites, and rebuilds only the chunks that read an edited cell (the cell and its four neighbours; `Engine::terrainCellChanged`). `Engine::setTerrain` installs a map, its style and the tile regions. 11 headless unit tests cover the map model, chunks, diamond tops, south and east faces of one and several levels, per-row edge selection on both faces, holes and the map edge, variants and missing tiles, chunk borders, and instance building. The `terrain_two_level` golden is a code-built 10×10 map with a plateau, a raised block, a three-level pillar, a dirt path, a hole and three heroes (in front of a face, on the plateau, behind the pillar), drawn from one chunk in 2 draw calls; it matches a CPU depth-buffer reference exactly. A render test on a 100×80-cell map checks that only visible chunks draw (4, then 1), one draw each, and that an edit rebuilds exactly the 3 chunks that read the cell, with every frame matching the reference. The overlay shows terrain chunks and quads drawn.

### ✅ M2.4 Ramps, stairs, block props and M2 demo
- **Goal:** ramps and stairs as general nearness planes; block props (flat top + south and east faces); the depth-offset-map shader variant writing `gl_FragDepth` (§4.6, §10.2). `demo_m2` shows a multi-level map with an overlay of nearness and height under the cursor.
- **Depends on:** M2.3.
- **Done when:** goldens for a ramp, a block prop and a depth-offset prop pass; all §4.5 goldens are green. **M2 acceptance met.**
- *Note:* §22 does not place block props and depth-offset maps in a milestone; they sit here because they extend the M2 depth rules.
- **Done:** PR #23. Ramps (rising north, east, south or west) and stairs (north, south) are `TerrainSurface::Slope` quads with a general plane through the cell's sloped surface (`planeThrough`), sized to the rows their corners span. A side whose ends differ stands on a triangular face row with its own tile (`rampSouthSide`, `rampEastSide`); a raised side and full rows below it use the cliff tiles, and neighbours read each side's lower end, so a ramp joins the level above without a face. With L = T, slopes rising south or east contain the view direction (1, 1, 1) and are seen edge-on: they get no top quad, and their raised side shows as cliff rows. `world::surfaceZ` gives the ground height at any point, interpolated across ramps and stairs. Block props (`render/block_prop.hpp`, GL-free): `splitBlockProp` cuts the artist's image of a w × d × h box into its top, south and east surfaces by the world point each texel shows, and `blockProp` places them as three sprites with flat, south and east planes. The depth-offset variant (`kFlagDepthOffset`, a second quad program selected per batch) reads Δ from the alpha of the atlas's parallel material array (`Atlas::setMaterial`, neutral 128) and adds 2Δ to the nearness (§4.6). `pickTerrain`/`Terrain::pick` find the surface that wins the depth test at a pixel from the tiles' alpha masks (§9.12), and `Engine::cursorTargetPixel` and `setOverlayNote` let a game show it in the F1 overlay. `obskur_devart` adds an isometric terrain sheet (`terrain.png`/`.json`: diamond tops, south and east cliff rows, ramp sides, ramps and stairs, all masked with integer maths). `demo_m2` (`apps/demos/demo_m2/`) builds a 48×48-cell map in 4 chunks from it, with plateaus, a raised block, pillars, ramps, stairs, a pond, crates and 16 walkers at ground height; the F1 overlay shows the surface, cell, level, nearness and world position under the cursor, and the log reports the view centre once a second. 9 new unit tests cover ramps in every direction, edge-on slopes, triangles, `surfaceZ`, block-prop splitting (each surface keeps its world area in texels), picking and the terrain sheet's masks. The `shapes_ramps` golden (ramps, stairs, an edge-on ramp, heroes standing on slopes), `shapes_block_prop` (heroes in front of both faces, on top and behind a crate) and `shapes_depth_offset` (a boulder whose bulge covers a hero beside it, next to the same boulder without the map) match the CPU depth-buffer reference exactly, and the §4.5 goldens stay green. CI runs `demo_m2` in both camera modes on Linux, under ASan + UBSan with the overlay, and on macOS. **M2 acceptance met:** the §4.5 worked-example scenes pass as goldens (`depth_worked_example`, `terrain_two_level`).

---

## M3 · Simulation

Acceptance (§22): controllable character on multi-level terrain; physics height-rule suite green.

### ✅ M3.1 Core utilities
- **Goal:** seeded RNG, deterministic trig, assertions, frame arenas and pools (§6.4 `core`, §3 invariants 5 and 6).
- **Depends on:** M0.3.
- **Done when:** unit tests pass, including fixed-output checks of the RNG and trig that must match on all three operating systems.
- **Done:** PR #24. `core/rng.hpp`: `Rng` is PCG32 (XSH RR) with seed and stream, `below` (unbiased by rejection), `range`, 24-bit `nextFloat`, 53-bit `nextDouble`, `uniform`, `chance`, `fork(salt)` for independent sub-streams, `advance(n)` in O(log n), and raw state for snapshots; `splitMix64` mixes seeds and ids. No standard-library distributions, whose algorithms differ between libraries. `core/det_math.hpp`: `det::sin`, `cos`, `sincos`, `atan2`, `sqrt`, `direction`, `angle` and `wrapAngle` use only +, −, ×, ÷, `floor` and `sqrt` (Cody–Waite reduction, series evaluated in double), so they are bit-identical everywhere and within 2 ulp of float. `obskur_core`, `obskur_sim` and the unit tests build with `-ffp-contract=off` (MSVC `/fp:precise`), since a fused multiply-add on Apple Silicon would change the last bits (`obskur_set_deterministic_math`, §18.1). `core/assert.hpp`: `OBSKUR_ASSERT` (Debug and development builds) and `OBSKUR_VERIFY` (always) with an optional `std::format` message and a replaceable handler (the default logs and aborts). `core/arena.hpp`: `FrameArena` bump-allocates with alignment, adds blocks when a frame outgrows it and merges them into one on `reset()`, so frames allocate nothing after the largest one. `core/pool.hpp`: `ObjectPool<T, N>` keeps objects at stable addresses in chunks and reuses freed slots last-in, first-out. `obskur_tests` now replaces the global `operator new` to count heap allocations (`support/alloc_counter.hpp`), for this and later zero-allocation tests. 17 unit tests cover the PCG32 reference outputs, seeds and streams, bounds and bias, `advance`, `fork` and state round trips, trig accuracy over 20,000 arguments, special values, the assert handler, arena alignment, growth and merging, and pools; two of them hash 1,000 RNG draws and 4,096 trig results to fixed values that must match on Windows, macOS and Linux. Also fixed the stale oblique wording of the block-prop and depth-offset rows in §4.6.

### ✅ M3.2 Scene, systems and components
- **Goal:** `Scene`, `SystemContext`, the phase scheduler (§7.3), `entt::dispatcher` events, `PendingDestroy` cleanup, the `OBSKUR_COMPONENT` macro with `entt::meta`, and the core `Transform` (with its previous copy) and `Sprite` components (§7.2).
- **Depends on:** M0.4, M3.1.
- **Done when:** unit tests cover phase order, deferred destruction, event delivery and meta field enumeration.
- **Done:** PR #26. `sim/scene` (headless, in `obskur_sim`): `Scene` owns an `entt::registry`, an `entt::dispatcher`, a `Scheduler` and a seeded `Rng`. `Scene::step(dt)` copies every `Transform` into its `PreviousTransform`, then runs the twelve §7.3 phases in order; after each phase it delivers queued events (§7.4) and then destroys the entities marked `PendingDestroy`, so event handlers can still read them. `SystemContext` carries the scene, registry, dispatcher, Rng, dt, step index and phase. Systems run in registration order within a phase; adding or removing systems from a running system takes effect when that phase ends. `spawn`, `destroyLater`, `flushDestroyed` and `teleport` (which sets the previous copy too, so a jump is not interpolated) cover entity lifetime; an `on_construct` signal gives every `Transform` its `PreviousTransform`. `OBSKUR_COMPONENT(Type, fields…)` (up to 16 fields, 32 since M8.1, MSVC's traditional preprocessor included) and `OBSKUR_TAG_COMPONENT(Type)` declare reflection functions found by argument-dependent lookup, and `registerComponent<T>()` puts the type and its fields into `entt::meta` in declaration order (idempotent; no static initialisers for the linker to drop); `fieldNames` and `findComponent` read them back. Core components: `Transform`, `PreviousTransform`, `Sprite` (image index until asset handles arrive in M4.1, pivot, billboard, flat, south- or east-face kind, flip, tint, `depthBias`, overlay, visible) and `PendingDestroy`. 8 unit tests cover phase and registration order, changes made while a phase runs, deferred destruction (after the phase's events, in bulk, twice-marked and null entities), event delivery at the end of the emitting phase in emission order, the previous transform and teleport, seeded scene Rngs, and meta registration, field order, reads and writes through meta, tags and the core components.

### ✅ M3.3 Extraction and interpolation
- **Goal:** `extract(scene, alpha)` fills the render list in frame-arena memory with interpolation, snapping and culling; the renderer no longer touches the registry (§9.2).
- **Depends on:** M2.4, M3.2.
- **Done when:** a determinism golden passes (two runs give identical frames), and a test shows zero heap allocations per frame in extraction.
- **Done:** PR #27. `render::extract` (GL-free, in `obskur_render_policy`) is the only bridge from the scene to the renderer. Once per frame it reads every visible `Sprite` with a `Transform`, interpolates the foot point between `PreviousTransform` and `Transform` with the frame's alpha, snaps it once per screen coordinate (§4.7), and gives it the nearness plane of its kind: billboard (`billboardSpritePos` and the plane at the snapped foot), flat, south face or east face, plus `depthBias`. It then culls against the view and appends quads to the render list. Items are sorted by layer, pipeline and entity id in a `FrameArena` scratch array, so equal-nearness sprites tie in stable entity order whatever the registry's storage order (§9.2, §4.7). The arena and the render list's grow-only storage mean steady frames allocate nothing. The `Engine` now owns a `Scene` (`scene()`, `setScene`): each fixed step runs `Scene::step` before the old fixed-update hook, and each frame extracts the scene after the debug sprites, with alpha from the loop (1 for `Engine::step(n)`). `spriteImages()` maps `Sprite::image` to atlas regions until asset handles arrive (M4.1). The render stats count scene sprites. 3 unit tests cover interpolation at three alphas, every sprite kind's position and plane, culling, hidden sprites, missing images, layer and entity-id order, and zero heap allocations over 10 frames of 2,000 moving sprites. In render tests, the `extract_determinism` golden runs a seeded scene of 12 flat tiles and 60 walkers, which turn with the scene's Rng and move with `det::direction`, for 90 steps in two separate engines. The two frames are identical bit for bit and match the golden, and a destroyed walker leaves the next frame. Another test shows that scene sprites draw exactly like the equivalent debug sprites, colour and depth.

### ✅ M3.4 Input actions
- **Goal:** pin nlohmann/json; keyboard, mouse and gamepad via SDL3; actions and axes from a JSON binding file; edges latched per fixed step (§7.1).
- **Depends on:** M3.2.
- **Done when:** unit tests drive synthetic events through to `pressed`, `released` and `axis`.
- **Done:** PR #28. nlohmann/json `v3.12.0` is pinned and linked privately into `obskur_sim`. `sim/input` is headless. `input::Devices` holds key, mouse-button and gamepad-button state by SDL's own numbers (USB HID scancodes, `SDL_BUTTON_*`, `SDL_GamepadButton`, `SDL_GamepadAxis`), gamepad axes, half-axes that act as buttons past 0.5, and the mouse position. It also counts presses since the last latch, so a tap between two steps survives; key repeat is not a new press. `parseSource` reads `key:Space`, `mouse:Left`, `pad:South` and `pad:RightTrigger+`. `input::Bindings::fromJson`/`toJson` load and save the binding file: named actions with any number of controls, and 2D axes from up, down, left and right controls plus an optional stick with a radial dead zone. Errors name the bad entry. `defaultBindings()` gives move, jump, interact, attack, dodge and pause. `input::Input::latch(devices)` turns the devices into per-step `down`, `pressed`, `released` and `axis` values. A tap gives `pressed` and `released` in the same step. Axes are in screen space (up is −y), and their length is capped at 1, so diagonals and key-plus-stick input are not faster. `platform/input_events` turns SDL events into device calls: it opens gamepads when they connect, resets them when they disconnect, and releases everything when the window loses focus. It checks every number `sim/input` relies on against SDL's headers at compile time. The scene owns an `Input` that `SystemContext::input` exposes. The engine feeds events the editor does not take into its devices, and latches them before each fixed step (§7.1); the entry point now also initialises SDL's gamepad subsystem. Loading bindings from the preference path waits for the virtual file system (M4.1). 7 unit tests cover source parsing, binding files (round trip and errors), pressed, down and released across steps with key repeat, taps between steps, two sources on one action, axes from keys, the stick dead zone and the length cap, half-axes, mouse buttons, focus loss, and a system reading input through its context.

### ✅ M3.5 Box2D integration
- **Goal:** the `Body` component, body creation and destruction via EnTT signals, Box2D move events writing `Transform.x/y`, terrain chain shapes per chunk from height contours, and the z-span side table for static shapes (§8.1).
- **Depends on:** M2.3, M3.2.
- **Done when:** unit tests confirm bodies follow Box2D, walls appear where the height grid changes, and chunk rebuilds replace their shapes.
- **Done:** PR #29. `physics::Body` (reflected) has a circle or box footprint, a desired `velocity`, and the height-layer fields that M3.6 fills (`vz`, `height`, `stepUp`, `onGround`, `groundZ`). The scene's EnTT construct and destroy signals create and destroy its Box2D body at the entity's `Transform`. Dynamic bodies have their rotation locked and zero friction, so they slide along walls. The scene now owns a `PhysicsWorld` and the `TileMap`. Its built-in `physics` system opens the physics phase: it hands `Body::velocity` to Box2D, steps, and writes `Transform.x/y` from Box2D's body move events. `teleport` moves the body too. `PhysicsWorld` keeps Box2D inside `sim/physics` behind opaque handles. `world::buildChunkWalls` (headless, Box2D-free) turns a chunk's height grid into wall segments with z-spans. It measures every cell edge the chunk owns (east and south, plus the map's west and north boundary) every 4 units, so ramp and stairs sides follow their slope in steps and a ramp's top joins the level above without a wall. Collinear pieces with the same span merge into one contour segment, and the map boundary is a wall of unbounded height. `PhysicsWorld::setTerrainChunk` builds one static body per chunk from them and records each shape's `[zBottom, zTop)` in the side table keyed by shape id. `Scene::setMap` builds every chunk, and `mapCellChanged` rebuilds the cell's chunk and the chunks owning its west and north edges, removing the old shapes from the side table. The walls are two-sided segments rather than chain shapes (decision-log entry). Until the height rules arrive (M3.6), every wall blocks. 8 unit tests cover a flat map's boundary, plateau and pillar contours, a ramp joining its upper level with stepped sides, chunk edge ownership and holes, body creation and destruction with the component and the entity, `Transform` following Box2D (with the previous copy and teleport), bodies stopped by cliffs and the map boundary, and chunk rebuilds that replace their shapes and spans and let a body through once a wall is gone.

### ✅ M3.6 Height-aware contacts and vertical solver
- **Goal:** the pre-solve rule, ground query, z gravity, step-up and step-down snapping, ledge policies and multiple floors (§8.2, §8.3, §10.6).
- **Depends on:** M3.5.
- **Done when:** the physics height-rule suite passes, with one test per row of the §8.2 table plus ramps, bridges and stacked floors.
- **Done:** PR #30. `physics::blocks(body, span)` is the §8.2 rule, and `physics::overlaps` the body-against-body rule. Box2D's pre-solve callback (`pointCount = 0`) and its continuous-collision callback both apply them to every contact. They read each body's `BodyHeight` (z, height, stepUp, onGround, ledge policy) from pooled Box2D user data and each static shape's span from the side table; both are written only between steps, so the callback is thread-safe. Box2D's contact recycling is off (`b2World_SetContactRecycleDistance(0)`): it skips the pre-solve callback for contacts that barely moved in xy, so a body jumping in place against a cliff stayed blocked. The ledge clause guards only grounded bodies on top of a drop they could not step down. `WallSegment`/`ZSpan` carry a `ledge` flag, which is false for the map boundary and where the lower side continues on another floor at the top's height (a bridge leaving a plateau). `buildChunkWalls` now covers every floor: upper-floor cells are decks half a level thick, whose edges toward holes are ledge walls `[top − L/2, top)`. `world::groundZ` is the highest floor surface at the foot point at or below `z + stepUp`, interpolated on ramps and stairs. After Box2D steps, the scene's vertical solver runs. A grounded body with `vz > 0` takes off. A grounded body snaps to ground within `stepUp` above or below it, and otherwise falls. In the air it integrates `g = 600` units/s² and lands with a `Landed` event (entity, impact speed). `Body` gains its `LedgePolicy` (fall or block). Walkable tops of static shapes join the ground query with Tiled colliders (M4). The height-rule suite has 11 unit tests: the rule itself; a body that pushed against a cliff and then jumps onto it; each §8.2 row in the real scene (a cliff blocks from below, a 4-unit step is climbed and descended, a 21-unit jump lands on a 16-unit ledge while a low jump falls back, walkers pass under a bridge deck, fall drops off a cliff while block holds at the edge, characters on and under a bridge pass through each other but collide on one level); ramps up and down without leaving the ground, with walled sides; bridges a guarded walker crosses end to end, with edges that hold it or drop it into the river; and stacked floors, holes and a body dropped onto a deck.

### ✅ M3.7 3D triggers and queries
- **Goal:** sensor events filtered by z-span into `TriggerEnter` / `TriggerExit`; ray, shape and overlap queries with z filtering (§8.4).
- **Depends on:** M3.6.
- **Done when:** unit tests show a jump over a pressure plate does not trigger it, and queries respect height.
- **Done:** PR #31. `physics::Trigger` (reflected) is a static Box2D sensor with a circle or box footprint and a height span relative to its `Transform.z`; the scene creates and destroys it with the component. Bodies now enable sensor events. After the vertical solver, the scene's physics system turns sensor begin and end events into xy pairs (an ordered map, so events come out in a fixed order), checks each body's extent `[z, z + height)` against the span, and emits `TriggerEnter` and `TriggerExit` on changes. Destroying either entity drops its pairs without an exit. `PhysicsWorld::castRay(from, to, z)`, `castCircle(from, to, radius, zMin, zMax)` and `overlapCircle(centre, radius, zMin, zMax)` filter Box2D's results by wall spans and body extents and ignore sensors; hits carry the body's entity. 6 unit tests cover walking across a plate, a jump over it, leaving and re-entering it vertically, destroyed visitors and triggers, rays at wall and body heights, and circle casts and overlaps on two levels.

### ✅ M3.8 Controllable character and M3 demo
- **Goal:** a player-control system, camera follow with deadzone and lookahead, and a Box2D debug-draw panel annotated with z-spans; `demo_m3` puts a character on multi-level terrain.
- **Depends on:** M3.3, M3.4, M3.7.
- **Done when:** the character walks, jumps onto ledges and falls off cliffs in `demo_m3` on all three operating systems. **M3 acceptance met.**
- **Done:** PR #32. `scene::playerControl` (add it to the gameplay phase) turns the screen-space `move` axis into a world velocity for every `PlayerControl` + `Body` entity, at `speed` scaled by the stick, and `jump` into `vz = jumpSpeed` on the ground; it records the facing (south, west, east, north) for animation. The camera now sits at the view's centre (audit finding 4): `Camera::position` is the projected point at pixel `⌊W/2⌋, ⌊H/2⌋`, so integer-expand grows the view around it. `Scene::follow(entity, {deadzone, lookahead, lookaheadSpeed, offset})` attaches the scene's `CameraRig`, which a built-in camera-phase system steps; the engine renders from its interpolated position while it has a target, and a teleport moves it without interpolation. `Engine::setTerrain` gives the scene the same map for collision, and `terrainCellChanged` copies the cell and rebuilds its walls. The F1 overlay's physics section counts bodies, triggers and wall shapes and has a "Collision with z-spans" switch: `render::buildPhysicsDebugDraw` turns the shapes in view (an AABB query, `Scene::physicsDebugShapes`) into world-space lines from each span's bottom to its top with labels, which the overlay projects over the frame. `demo_m3` puts a devart character on demo_m2's map (now shared in `apps/demos/common`); `--autopilot` drives the gamepad through the input actions to walk into the plateau's cliff, jump onto the ledge, walk off it and stroll on, logging `demo_m3: acceptance ok`. CI runs it on Linux (pixel and smooth cameras, and under ASan with the overlay and debug draw) and macOS; Windows runners have no OpenGL, so a unit test runs the same walk, jump and fall headless on all three. Building the demo found that Box2D's contact recycling skipped the height rule for a body jumping in place against a cliff; PR #31 turned it off. 11 new unit tests and 4 new render tests cover screen-to-world directions, facing, walking at stick speed, jumping only from the ground, the deadzone, lookahead, follow/teleport/target loss, the headless acceptance path, debug shapes with spans and trigger states, the debug-draw lines and labels, view bounds, the centred camera at odd view sizes, the engine following the rig, the terrain feeding the scene's map, and the overlay drawing the shapes.

### ✅ M3.9 Input recording and replay tests
- **Goal:** record input per fixed step; replay through `Engine::step` and compare frame hashes (§18.2 "Replays").
- **Depends on:** M3.8.
- **Done when:** a recorded `demo_m3` session replays to identical frame hashes in CI.
- **Done:** PR #33. `input::InputRecording` holds one `InputFrame` per fixed step: each action's down/pressed/released bits, each axis and the mouse, named by the bindings' actions and axes. It saves and loads as JSON (`obskur-input`, version 1) with runs of equal steps stored once and floats that round-trip exactly. `Input::capture` and `Input::replay` move a step's state in and out by name, so a replay survives reordered or added bindings. `Engine::startRecording`/`stopRecording` append the latched input of every fixed step; `Engine::playRecording` makes each fixed step take the next frame instead of latching the devices (their edges are still cleared) until the frames run out. `scene::stateHash` (FNV-1a, `core/hash.hpp`) covers the step count, the RNG, every transform by entity id, body motion and the camera rig; `Engine::lastTargetHash` hashes the captured target. The entry point logs both after a run (`--capture-frames` reads frames back), and `demo_m3 --record FILE` (with `--autopilot`) / `--replay FILE` log the state hash every 60 steps. CI records the autopilot session and replays it on Linux (pixel and smooth cameras) and macOS, and diffs every hash line. 4 unit tests cover capture and replay by name (taps included), the JSON round trip and its errors, a scene replaying to the same state hash at every step while any changed input diverges, and FNV-1a's reference values; a render test replays a recorded session through `Engine::step` in a fresh engine with identical frame and state hashes at every step, ignoring the devices until the recording runs out.

---

## M4 · Content

Acceptance (§22): a Tiled-authored map renders and reloads live, with an animated hero.

### ✅ M4.1 Asset manager and virtual file system
- **Goal:** typed `Handle<T>`, load groups, reference counts, the magenta-checker placeholder, a small `std::jthread` job system for decoding with GL uploads on the main thread, and the loose-folder VFS (§13.3, §7.1 threads).
- **Depends on:** M3.2.
- **Done when:** unit tests cover reference counting, placeholders on failure and async load completion.
- **Done:** PR #34. `core/job_system`: a worker pool on `std::jthread` (plain `std::thread` where the standard library lacks it), hardware threads − 1 (1–4) by default, and 0 workers to run jobs inline. `sim/assets/vfs`: virtual paths (`/`-separated, no `..` or absolute paths) over loose folders, later mounts overriding earlier ones, `resolveRelative` for files that reference others, and modification times. `sim/assets/asset_manager`: typed, reference-counted `Handle<T>` over a type-erased slot table, one asset per (type, path); `load` decodes on a worker, `loadNow` waits, `add` registers an in-memory asset; `update()` hands results over on the main thread and fires `onReady` there (GL uploads); failures are logged and read as the type's placeholder (the image one is a 16×16 magenta/black checker); results for assets freed mid-decode are dropped; `reload` replaces in place and keeps the old value on failure; decoders read referenced files through `LoadContext`, which records dependencies; `LoadGroup` holds a scene's references and reports readiness. The `Engine` owns the manager, mounts `AppDesc::assets.folders`, calls `update()` at the start of each frame and packs every image asset into the atlas at `spriteImages()[handle.id()]`, so `Sprite::image = handle.id()` draws it. Audit finding 7: texels with alpha < 0.5 are discarded (`assets::isOpaque`) in the quad shader, the picking masks and the test references; `atlas_sampled` and `texel_integrity` were regenerated and still match their CPU composites. 10 unit tests and 1 render test cover the job system, paths and mounts, reference counts and id reuse, placeholders on failure, async completion with hand-over on the main thread, stale results, dependencies and reload, and drawing loaded and failed images.

### ✅ M4.2 Aseprite import and animation
- **Goal:** import exported JSON + PNG: tags as clips, directional sets with mirror rules, frame events, `pivot` / `hit:*` / `attach:*` slices and `@normal` / `@emissive` / `@depth` layers; the `Animator` component and system (§11, §13.2).
- **Depends on:** M4.1.
- **Done when:** import tests pass on committed fixture exports; a golden shows the right frame after `n` steps.
- **Done:** PR #35. `sim/anim/sprite_sheet` reads Aseprite JSON exports (json-array, or json-hash ordered by frame number): frame rectangles and durations; tags as clips with their play direction (forward, reverse, ping-pong, ping-pong reverse) and repeat count, unrolled into one cycle's frame sequence; `name_dir` tags as directional sets in 8 directions, with per-sheet mirror rules (west = east flipped by default) and diagonal fallbacks; frame events from tag user data or a `<sheet>.events.json` sidecar; `pivot`, `hit:*`, `attach:*` and `light:*` slices per frame; and the optional `@normal`, `@emissive` and `@depth` sheets beside the PNG. Sprite sheets are assets (`AssetTraits<SpriteSheet>`, the magenta checker as placeholder), and the engine packs them like images, with `@normal` and `@depth` combined into the material array. `Sprite` gains a source rectangle (`srcPos`, `srcSize`) that extraction draws from. The `Animator` component (sheet id, clip, direction, speed) is advanced by the scene's built-in `animation` system (first in the animation phase) in integer microseconds; it writes the frame, pivot and flip into the `Sprite`, keeps the frame when turning within a set, holds the last frame when a repeat count runs out, and emits `AnimationEvent`s. `Scene::assets()` gives systems the asset manager. The `tests/fixtures/aseprite/hero` export (18 frames from the devart character: walk south, east and north, a ping-pong idle, a one-shot attack with hitbox events, pivot, hit and attach slices, and normal and depth layers) is built by `make_hero.py`. 7 unit tests cover the import, mirror rules and fallbacks, play directions and errors, timing, events, repeat counts and the system; the `anim_hero` golden shows five heroes after 40 steps (one mirrored by a diagonal fallback) and matches a CPU composite of the expected frames.

### ✅ M4.3 `obskur_cook aseprite`
- **Goal:** the cook tool that runs the Aseprite CLI to produce the committed PNG + JSON (§13.2).
- **Depends on:** M4.2.
- **Done when:** the tool re-exports the fixtures byte-for-byte on a machine with Aseprite installed (manual check; CI does not need Aseprite).
- **Done:** PR #36. `obskur_cook` (`tools/cook/`, a GL-free `obskur_cook_lib` plus the CLI) gets its first command: `obskur_cook aseprite [--aseprite PATH] [--check] <file.aseprite | folder>...`. For each source it lists the layers (`-b --list-layers`), exports every layer but the material ones as a horizontal strip with `--data <name>.json --format json-array --list-tags --list-slices --list-layers`, then one sheet per material layer present (`--layer @normal` and so on), all in the source's folder so the JSON names the PNG without a path. `--check` exports into a temporary folder and fails if any committed file differs, which is the manual byte-for-byte check: `obskur_cook aseprite --check tests/fixtures/aseprite`. Arguments are quoted for the platform's shell. 3 unit tests cover the runs and layer parsing, quoting and source discovery, and (on Linux and macOS) a whole cook and check through a stand-in Aseprite script. The fixture's `hero.aseprite` came with M4.2; if a real export differs from the committed files (for example in the version string), the real export is committed.

### ✅ M4.4 Tiled import and prefabs
- **Goal:** isometric `.tmj` / `.tsj` into `TileMap` (object positions converted from Tiled's isometric units to world units): Height, Ground/Decor, CliffFace and GroundCover layers; Entities via JSON prefabs with meta-applied properties; Collision objects with z-spans; per-tile collision and animation. Zones and Lights layers, map properties and the RPG object classes (Warp, Spawn, Spawner, …) are parsed and stored for later milestones. Each object keeps its Tiled object id for persistent ids (§13.1, §7.5).
- **Depends on:** M3.5, M4.1.
- **Done when:** import tests pass on fixture maps, and a golden of a Tiled map matches its code-built equivalent from M2.
- **Done:** PR #37. `sim/world/tiled_map` reads isometric `.tmj` maps (CSV layer data, `tilewidth = 2 · tileheight`) with external `.tsj` or embedded tilesets, grid and image-collection tilesets, flip flags, group layers, custom properties (classes included), tile collision shapes and animations, and object layers converted to world units; `buildTileMap` turns Height, Ground, Decor and CliffFace layers into a `TileMap` (new: per-cell top and face tile overrides and decor tiles on flat, south, east or billboard surfaces) and Collision objects and tile shapes into colliders with z-spans. Terrain geometry draws the overrides and decor, and the quad shader steps animated tiles through frame strips on a fixed-step clock. `sim/scene/prefab` applies JSON prefabs through `entt::meta` (components gain an `emplace` meta function; enums are registered by name), and `sim/scene/map_loader` builds the terrain style from tile `style` properties, cuts and packs the drawn tiles, adds the colliders as static walls (`PhysicsWorld::setStaticSegments`) and spawns Entities objects from prefabs with property overrides and a `PersistentId` (map path hash + object id). `Engine::loadMap` puts it together. Fixtures in `tests/fixtures/tiled/` (from `make_tiled.py`): the M2 two-level map painted in Tiled, whose tile images are checked against the code-built tiles and which loads to the unchanged `terrain_two_level` golden, and a features map with ground, decor, an animated torch with tile collision, a painted cliff face, collision objects, a Warp and two prefab heroes (new golden `tiled_features`). 7 unit tests and 3 render tests.

### ✅ M4.5 Cliff rules and Tiled project export
- **Goal:** configurable cliff-face tile rules for south and east faces (§10.2, §10.3); `obskur_cook tiled-project` generating custom property types from `entt::meta` (§13.1).
- **Depends on:** M4.4.
- **Done when:** cliff-rule unit tests pass; the generated project opens in Tiled 1.12 with component fields listed.
- **Done:** PR #38. `TerrainStyle::cliffRules`: ordered rules matching a face row's edge, its row position (top, middle, bottom, single) and the cell's terrain, each with tile variants picked per cell and level; the plain edge tiles stay the fallback. Tiled tiles declare them in their `style` property (`southCliff:any/bottom/3`), sorted most specific first. `scene::registerEngineTypes()` registers the engine's components and enums without a scene, `markAssetField` flags asset-id fields, and `scene::tiledProjectJson` generates the project's property types from `entt::meta`; `obskur_cook tiled-project [--check] <file>` writes or checks it. `tests/fixtures/tiled/obskur.tiled-project` is the generated file, and a unit test keeps it current. 4 unit tests cover rule matching, geometry with rules, parsing and the project. Opening the project in Tiled 1.12 is a manual check, not done here (no Tiled in CI).

### ✅ M4.6 Segment props
- **Goal:** upright props whose base is a line segment at any angle in the xy plane (fences, walls, ledges and ruins that run diagonally), with the nearness plane derived from the segment's two end points; Tiled polyline objects of class `Segment` and prefab support (§4.6, §1.2).
- **Depends on:** M4.4.
- **Done when:** goldens pass for a character walking along both sides of a diagonal fence and through a gap in it, and the fence's Box2D collider matches its segment.
- **Done:** PR #39. The `SegmentProp` component (`b`, the segment from the foot point; `section`, the world length one image covers, repeated along the segment; `height`; `solid`) with `SpriteKind::Segment`: extraction draws the sprite on the plane through the segment and the vertical (`planeThrough`; the billboard plane when the segment is seen edge-on), once per section. A solid prop gets a static Box2D segment over `[z, z + height)` in its own group, removed with the prop. Tiled `Segment` layers: each polyline (or polygon) edge spawns the object's prefab with `SegmentProp.b` set to the edge. 3 unit tests cover the collider (ray casts by height and extent, removal), a body sliding along a fence and walking through its gap, and Segment layers; the `segment_fence_behind`, `segment_fence_gap` and `segment_fence_front` goldens show a character on both sides of a diagonal fence and in its gap.

### ✅ M4.7 Hot reload and M4 demo
- **Goal:** mtime polling in dev builds; live reload of textures (re-packed in place), shaders and maps (§9.4, §13.1, §13.3). `demo_m4` loads a Tiled map with an animated hero.
- **Depends on:** M4.3, M4.6.
- **Done when:** saving the map in Tiled updates the running demo without a restart. **M4 acceptance met.**
- **Done:** PR #40. `AssetManager::pollChanges` records the modification times of each asset's own file before reading and of the files its decode read after, and reloads live assets whose files changed, appeared or vanished (skipping ones still decoding). The engine polls every `AssetDesc::pollSeconds` in development builds: images are re-packed in place, a reloaded map is applied again (tiles re-packed, terrain and walls rebuilt, entities with the same `PersistentId` kept where they stood), and `shaders/<file>` overrides in the mounted folders rebuild the quad programs, keeping the running ones on a compile error. The devart palette is darker and muted toward dusk (audit finding 5). `demo_m4` loads `assets/maps/demo_m4/demo_m4.tmj` (an image-collection tileset over the devart terrain sheet, a plateau with a ramp, a pond, animated torches, a fence and the hero prefab with the Aseprite sheet) from the source tree, so saving the map in Tiled updates the running demo; its `--autopilot` checks the walk and idle clips in CI. A unit test covers polling (changed, created and deleted files); render tests cover a map reload (a recoloured tile and a repainted cell, the hero keeping its place) and shader overrides (applied, a broken one ignored, removal restoring the built-in); the `demo_m4_map` golden shows the demo map. **M4 acceptance met.**

---

## M5 · Lighting

Acceptance (§22): neutral-light identity holds; lighting goldens.

### ✅ M5.1 Pass list, G-buffer and composite
- **Goal:** the pipeline as a list of pass objects with named inputs and outputs; G-buffer A/N/E + depth with binary alpha; linear-space composite with exact sRGB decode and encode (§9.5, §9.6, §9.11).
- **Depends on:** M4.7.
- **Done when:** the neutral-light identity golden is bit-exact against source art.
- **Done:** PR #41. `render::Pipeline` holds `Pass` objects with named inputs and outputs (`FunctionPass` for the engine's own); games add, insert before or after, replace, remove or disable passes by name, and the pipeline refuses to run a list where a pass reads a target no earlier enabled pass writes. The engine's list is `gbuffer` (opaque quads and terrain into A, N, E and the output's depth; quads write albedo with material id 0, the default up normal and no emissive until M5.2), `lighting` (a neutral L for now), `composite` (C = decode(A) · L + decode(E) in RGBA16F) and `resolve` (C encoded to sRGB and rounded into the low-resolution target), then the upscale. The frame's alpha is now 1 everywhere. A test checks the pass list; the `neutral_identity` golden draws every 8-bit code per channel and matches the source texels bit for bit, and every earlier golden is unchanged in colour (`texel_integrity` only changed alpha); a replaced lighting pass scales linear albedo within one code.

### ✅ M5.2 Normal and emissive maps
- **Goal:** parallel material arrays, analytic default normals, tangent-to-world bases per surface kind, emissive output; devart gains analytic normal maps (§9.4, §9.6).
- **Depends on:** M5.1.
- **Done when:** goldens of the normal and emissive buffers pass.
- **Done:** PR #42. The atlas keeps two parallel arrays of the albedo's layout: materials (RGB a tangent-space normal, 0 meaning none; alpha the depth offset) and emissive (RGB emissive, alpha specular). Every quad's tangent-to-world basis comes from its nearness plane (`render/surface.hpp`, mirrored in the quad shader): one pixel up the surface is screen up, one pixel right made orthogonal is screen right, which gives the §9.6 bases for flats, faces and billboards and a basis for ramps. Texels without a normal map get the surface's own normal, billboards (0.42, 0.42, 0.8); mirrored sprites mirror their normals. The quad shader writes N (encoded normal, specular in alpha) and E. Sprite sheets upload `@emissive`; `materialFromNormalMap` turns a normal map into a material image. devart writes `tiles@normal.png`, `character@normal.png` and `terrain@normal.png`: bumps from the art's own shading, and a rounded character. A test checks the bases against §9.6; the `gbuffer_normal` and `gbuffer_emissive` goldens show devart terrain with a ramp and faces, a normal-mapped character, a plain hero and a glowing lantern, and the glow adds to the final frame.

### ✅ M5.3 Hemisphere ambient and sun
- **Goal:** the environment struct, hemisphere ambient, and a sun with configurable wrap from a fixed time of day (§9.7).
- **Depends on:** M5.2.
- **Done when:** lighting goldens pass for a few sun angles.
- **Done:** PR #43. `scene::Environment` (on `Scene::environment()`): `lit`, time of day and noon elevation, sky and ground colours with an ambient intensity, sun colour, intensity and wrap; colours are sRGB and decoded exactly. The sun rises in the east at 6, stands south at 12 and sets in the west at 18, fading over the last degrees above the horizon. The lighting pass computes `mix(ground, sky, N.z·0.5 + 0.5) + sun · max((N·L + w)/(1 + w), 0)` from the G-buffer normal; texels of the unlit material (255, which the background is cleared to) take neutral light, and an unlit environment fills neutral light, so every earlier golden is unchanged. Unit tests cover the sun's path and the colour decoding; the `lit_sun_08`, `lit_sun_12` and `lit_sun_17` goldens light devart terrain, a normal-mapped character, a plain hero and a lantern, and check that the morning sun favours the east face and the noon and evening sun the south face.

### ✅ M5.4 Point and spot lights
- **Goal:** the `Light` component, a light UBO, screen-quad bounds `[sx ± 1.415·r] × [sy ± 1.225·r]`, windowed falloff, flicker, banded specular, up to 128 lights (§9.7).
- **Depends on:** M5.3.
- **Done when:** goldens pass for a light at several heights; Tiled `Lights` objects spawn lights.
- **Done:** PR #44. The `Light` component (`kind` Point or Spot, sRGB `color`, `intensity`, `radius`, spot `direction`, `coneDegrees` and `softness`, `flicker` and `flickerHz`, `enabled`). Each frame the engine gathers the enabled lights, interpolated like sprites and culled to their screen bounds `[sx ± 1.415·r] × [sy ± 1.225·r]`, at most 128, into a std140 uniform buffer; the lighting pass draws one instanced quad per light over those bounds and adds, at every lit pixel, the light's colour × a windowed smooth falloff (1 at the light, 0 at the radius) × (N·L + a Blinn specular toward the camera in three bands), with the pixel's world position rebuilt from depth (§4.4). Spot lights fade across the edge of their cone. Flicker is smooth value noise on the fixed-step clock, seeded per entity. Lights shine in lit environments only. Tiled `Lights` layers spawn a light per object, `height` above the ground (16 by default) unless it has a `z`, with plain property names as `Light` fields. `RenderStats::lights` counts them. Unit tests cover flicker and Tiled lights (colour, kind, height, a dotted override); the `lit_point_04`, `lit_point_16` and `lit_point_40` goldens show a point light at three heights with a spot light beside it at night, and check that the ground under the light dims as it rises and that off-screen lights are culled.

### ✅ M5.5 Light banding and dither
- **Goal:** intensity quantised to N bands with a world-anchored Bayer offset (§9.7).
- **Depends on:** M5.4.
- **Done when:** banding goldens pass, and a camera-scroll test shows the dither does not crawl.
- **Done:** PR #45. `Environment::lightBands` (0: off) and `bandDither`. The composite quantises the light's intensity (its largest channel) to even steps of perceived brightness (intensity^(1/2.2)), `lightBands` per unit, after a 4×4 ordered Bayer offset of `bandDither` bands, and scales the light by the quantised over the true intensity, so the hue is kept: `L′ = L · q(I + bayer·Δ)/I`. The Bayer cell comes from the pixel's projected world coordinates, so the pattern is anchored to the world. Unlit texels are never banded. The `lit_banded_4` and `lit_banded_8` goldens band the night scene's point light; a uniform floor under a light shows at most one colour per band without dither; four camera scrolls by 1 to 7 pixels give frames identical wherever they overlap.

### ✅ M5.6 Translucent forward pass
- **Goal:** far-to-near translucent instances, depth-tested without depth write, lit per instance from the same UBO (§9.9).
- **Depends on:** M5.4.
- **Done when:** goldens of smoke near a light pass.
- **Done:** PR #46. `Sprite::translucent` puts a sprite in the new `Layer::Translucent` bucket; extraction sorts it far to near by the nearness of its foot point (ties by entity id). A `translucent` pass between the composite and the resolve draws the bucket into C, with the G-buffer depth attached: depth tested (`GL_LEQUAL`) but not written, premultiplied blending in linear space. The quad shader's `TRANSLUCENT` variant lights each instance once in the vertex shader, at the world point seen at its rect's centre: hemisphere ambient and the sun for the billboard normal, plus every point and spot light from pass 3's uniform buffer (falloff and cone, no Lambert term); an unlit environment gives neutral light. Emissive maps add on top. The art's alpha is used as is (not cut at 0.5). `RenderStats::translucentQuads` counts them. The `translucent_smoke` golden puts four smoke puffs in the night scene: two lit warm by a point light, one in the dark and one half hidden behind the plateau. Tests check the unlit blend against the exact sRGB maths, that a light brightens a puff, that the nearer of two overlapping sprites is on top whatever their spawn order, and that an opaque sprite hides translucent ones behind it.

### ✅ M5.7 Light sprites and emitter slices
- **Goal:** authored light sprites added into the light buffer within a z-span, so a glowing object can cast a hand-drawn pool of light; `light:*` Aseprite slices that spawn point lights on emissive sprites and follow their animation (§9.7, §13.2, §1.2).
- **Depends on:** M5.5, M4.2.
- **Done when:** goldens pass for a glowing tree whose light pool lights the ground but not a wall behind it, and for a torch sprite whose slice light moves with its frames.
- **Done:** PR #47. The `LightSprite` component (`image`, `pivot`, `srcPos`/`srcSize`, `kind` Flat or Billboard, sRGB `color`, `intensity`, `below`/`above`, `enabled`) is drawn like a sprite at its entity's foot, one texel per pixel, additively into L after the point lights: each texel adds decode(rgb) × alpha × colour × intensity to lit pixels whose rebuilt world height lies within [foot z − below, foot z + above]. Up to 128 per frame, through a second uniform buffer; banded like every light. Emitter slices: every `light:*` slice on an animated sprite's current frame becomes a point light at the slice's pivot, in the sprite's billboard plane (mirrored with the sprite), with `color`, `radius`, `intensity`, `flicker`, `flickerHz` and an optional `height` from the slice's user data (`scene::parseEmitterLight`). `RenderStats::lightSprites` counts light sprites; emitter lights count in `lights`. The `light_sprite_tree` golden shows a glowing tree's pool on the grass in front of the plateau, whose south face stays exactly as without it; `torch_slice_0` and `torch_slice_2` show the torch fixture (`tests/fixtures/torch`) with its flame light swaying left and right. A unit test covers the slice data parser.

### ✅ M5.8 Render debug panel and M5 demo
- **Goal:** the buffer viewer (albedo, normals, nearness, height, light), pass toggles and `GL_TIME_ELAPSED` timings (§9.12, §17 Render); `demo_m5` is a lit night scene.
- **Depends on:** M5.6, M5.7.
- **Done when:** all lighting goldens and neutral-light identity are green. **M5 acceptance met.**
- **Done:** PR #48. A `debug view` pass before the resolve replaces C with a buffer view (`render::DebugView`: albedo, normals, nearness, height in 8-unit hue bands, light, emissive), so each view's 8-bit codes reach the target exactly; `Engine::setDebugView` picks it. `Engine::setPassEnabled` switches passes and refuses (with the reason) a change that would leave a pass reading a target nothing writes; light sprites became their own pass so they can be switched off. `gfx::GpuTimers` times every pass with `GL_TIME_ELAPSED` queries kept for three frames, so reading never stalls (`Engine::passMilliseconds`). The F1 overlay's Render panel has the view selector, a checkbox and GPU time per pass, and the light counts. `demo_m5` is the demo_m4 map at night (`assets/maps/demo_m5`, whose `Lights` layer lights each torch tile) with light pools and rising smoke at the torches and a lantern on the hero; CI runs its autopilot, which shows the buffer views and checks the lights, pools, smoke and pass timings. Tests: albedo, normals and emissive views equal the G-buffer read back exactly; goldens of the nearness, height and light views and of the demo_m5 map at night; pass toggles; GPU times for every pass. All lighting goldens and the neutral-light identity are green. **M5 acceptance met.**

---

## M6 · Shadows and grounding

Acceptance (§22): shadow goldens; GPU budget met on real hardware.

### ✅ M6.1 Contact and blob shadows
- **Goal:** the S buffer and flat ellipse decals at `groundZ`, multiplied in composite (§9.8).
- **Depends on:** M5.8, M3.6.
- **Done when:** goldens pass, including a character jumping off a cliff with its shadow on the ground below.
- **Done:** PR #49. A `shadows` pass before the composite clears S (RGBA8) to 1 and draws a `BlobShadow` (radius, strength, fadeHeight, enabled) for each entity: a flat disc at its ground (the Body's `groundZ`, else the highest floor at or below its foot), one instanced quad per disc over its projected bounds, two steps (core and rim), with `GL_MIN` blending so overlapping discs keep the darker (`gfx::BlendMode::Min`). The disc only shades pixels whose depth puts them within 1.5 nearness units of its plane, so the entity's own feet (2 nearer one row up), cliff faces and lower ground stay unshadowed. The disc shrinks to half and fades to 30% as the entity rises over `fadeHeight`. The composite multiplies the light of lit texels by S before banding. `RenderStats::blobShadows` counts them. The demo hero prefab now has one. The `shadow_blob_cliff` golden shows characters on the ground, on the plateau by its edge (the disc stops at the edge) and 20 above the ground past the cliff (the shadow on the ground below); tests check the ground under each is darker, their feet and the cliff face are unchanged, and the size and fade with height. Known limit: on ramps and stairs the flat disc shades only the part near its height.

### ✅ M6.2 Silhouette shadows
- **Goal:** sprite alpha sheared onto the ground along the sun direction (§9.8).
- **Depends on:** M6.1.
- **Done when:** goldens pass for several sun angles.
- **Done:** PR #50. A `SilhouetteShadow` (strength, enabled) on an entity with a Sprite shears the sprite's current frame onto the ground under it along the sun: an upright texel h above the ground falls at `−h·(Lx, Ly)/Lz`. The shadow pass, now before lighting, draws one quad per sprite over its shadow's projected bounds (`render::silhouetteBounds`); each ground pixel solves for the sprite texel the sun projects onto it and samples its alpha nearest (flips included), writing `1 − strength` into S.g with `GL_MIN`. Blob shadows moved to S.r. The lighting pass multiplies the sun's term by S.g, so silhouettes remove sunlight and keep the ambient; the composite multiplies all light by S.r. Like blobs, a silhouette lands only on the ground at its entity's ground height (walls and lower ground wait for the heightfield, M6.3–M6.4). Silhouettes are drawn while the scene is lit and the sun is above about 8°. `RenderStats::silhouettes` counts them. Goldens `shadow_silhouette_08`, `_12` and `_16`: two characters' shadows in the morning (long, toward the north-west), at noon (short, behind them) and in the evening (toward the east); tests check that the changed pixels only darken and lie away from the sun, the side toward the sun is unchanged, and none are drawn at night.

### ✅ M6.3 Shadow heightfield
- **Goal:** the world-space `RG16F` heightfield around the camera, `GL_MAX` blending, chunk heights re-rasterised on change and `Occluder` footprints stamped each frame (§9.8).
- **Depends on:** M6.1.
- **Done when:** a golden of the heightfield debug view passes.
- **Done:** PR #51. `render::Heightfield`: a 256 × 256 `RG16F` texture (new `gfx::TextureFormat::RG16F`) at 2 world units per texel, re-centred each frame on the ground point at the frame's centre (snapped to whole texels). R is the highest occluder top and G minus the lowest bottom, so the `GL_MAX` blend (new `gfx::BlendMode::Max`) keeps one span per texel; the cleared value (−1000, −1000) is empty. Terrain columns come from a whole-map texture that the CPU rasterises (`render::rasterizeTerrain`: the highest floor surface at each texel centre, solid below) when the terrain is set, and again only for a changed cell and its neighbours (`Engine::terrainCellChanged`, a sub-region upload). Each frame the new `heightfield` pass copies the terrain under the window and stamps every `Occluder` (disc or box footprint, `[bottom, top]` above the foot; registered with `OccluderShape`) at its interpolated foot. `DebugView::Heightfield` shows it top-down in the render panel. Tests: rasterised plateau, ground and a re-rasterised cell (only its 3 × 3 cells rewritten); the `heightfield_view` golden with the terrain, a tree (trunk and canopy) and two crates, and checks that ground, plateau, crates and canopy differ and off-map texels are empty. One span per texel: a canopy over the ground reads as a column down to it (§23).

### ✅ M6.4 Ray-marched sun and light shadows
- **Goal:** 16–32-step ray march with Bayer-jittered start for dithered penumbrae; per-light opt-in (§9.8).
- **Depends on:** M6.3.
- **Done when:** shadow goldens pass, and the GPU budget in §19 is measured on real hardware. **M6 acceptance met.**
- **Done (goldens):** PR #52. The shadows pass gains a fullscreen sun march after the silhouettes: each pixel's world point is reconstructed from depth, pushed 1.5 units off the surface along its G-buffer normal (faces turned from the sun are skipped, lambert already darkens them), and stepped 24 times, 4 units apart, toward the sun from a Bayer 4 × 4 offset anchored to the world, so the penumbrae dither without crawling as the camera moves. A step inside a heightfield texel's span `[−G, R]` writes 0 into S.g with `GL_MIN`, like a silhouette. It runs while the scene is lit, the sun is above about 3° and the new `Environment::terrainShadows` (default on) is set. Point and spot lights opt in with the new `Light::shadows` (default off): the light shader marches 16 jittered steps from the surface to the light and drops the light where one is blocked. The shadows and lighting passes now read H. Goldens `shadow_sun_08` and `shadow_sun_17` (the plateau's shadow falls west in the morning and east in the evening; the changed pixels only darken and their centre lies on the side away from the sun) and `light_shadow_wall` (a lamp behind an invisible box occluder: the ground behind it is darker than with shadows off, the ground beside the lamp unchanged); no sun shadows at night, unlit or turned off. The lit goldens (`lit_sun_*`, `shadow_*`) were regenerated; the lighting test's face check now renders without terrain shadows, since the ramp shadows its probe in the evening. `demo_m5 --bench [--resolution 640x360]` renders the demo map in the afternoon sun in three phases (no ray-marched shadows, sun shadows, sun and light shadows) and logs the average GPU time per pass and the shadows' cost (PR #53). **Measured** on an NVIDIA GeForce RTX 5080 (driver 621.40, Windows, MSYS2 GCC release build): all passes take 0.035 ms without ray-marched shadows, 0.100 ms with sun shadows and 0.069 ms with sun and light shadows at 640 × 360, and 0.030, 0.038 and 0.051 ms at the default 256 × 144 framebuffer; the differences are at the timer's noise level and far inside the 4 ms budget. The §19 reference, a mid-range laptop iGPU, is still unmeasured; a 20× slower GPU would stay under 2.5 ms. **M6 acceptance met.**
- **Demo (added in PR #101):** `demo_m6` on the demo_m3 terrain: the hero's blob and silhouette shadows, standing stones as occluders, ray-marched sun shadows sweeping through a fast day (T toggles them), and a lamp whose light casts shadows at night. Its `--autopilot` falls off the plateau with the blob shadow on the ground below and checks the shadow pass (CI runs it). The shadow benchmark stays in `demo_m5 --bench`.

---

## M7 · Colour and atmosphere

Acceptance (§22): palette-closure test; day/night demo.

### ✅ M7.1 Palette mode
- **Goal:** `.hex` / `.gpl` loading, the 64³ OKLab nearest-colour LUT built on the GPU, world-anchored dither (§9.11).
- **Depends on:** M5.8.
- **Done when:** the palette-closure test passes; OKLab conversions are unit-tested.
- **Done:** PR #55. `core/color` has the exact sRGB transfer functions and OKLab both ways; `assets::parseHexPalette` / `parseGplPalette` / `parsePalette` read Lospec `.hex` and GIMP `.gpl` files (1–256 colours, errors name the line). `render::PaletteLut` builds a 64³ `RGBA8` 3D texture (new `gfx::Texture3D`, rendered slice by slice through `Framebuffer::attachColorLayer`): each texel holds the palette colour nearest in OKLab to the sRGB colour (x, y, z)/63, the palette sent in a uniform buffer (binding 5). With a palette set (`Engine::setPalette`, `loadPalette` through the asset folders, `clearPalette`), the resolve adds a world-anchored 4 × 4 Bayer offset of ±dither/2 sRGB codes (default 24, `setPaletteDither`) and looks the pixel up, writing the palette colour's bytes exactly; the debug views bypass it. Tests: OKLab against the reference values, round trips and grey; `.hex`/`.gpl` parsing and errors; the GPU LUT matches a CPU nearest search on 10 slices; **palette closure** on the lit scene (sun, a point light, six light bands) with and without dither, golden `palette_devart`; moving the camera by 8 pixels leaves the overlapping pixels unchanged (the dither is anchored to the world); clearing the palette restores the frame; the normals view bypasses it.

### ✅ M7.2 Grading LUTs
- **Goal:** `1024×32` strip PNGs as 3D textures; blend of two LUTs; a banded, world-anchored dithered vignette whose colour and strength come from the environment (§9.11, §1.2).
- **Depends on:** M7.1.
- **Done when:** an identity LUT with the vignette off leaves the frame bit-exact; grading and vignette goldens pass.
- **Done:** PR #56. `render::lutFromStrip` unpacks an N² × N strip (N 2–64; tile = blue, column = red, row from the top = green) and `identityLutStrip` makes the identity. `Environment::gradeLut` and `gradeLutB` name LUTs (asset paths of PNG strips, loaded and cached on first use, or ones added with `Engine::addGradingLut`; `Engine::kIdentityLut` is built in; a missing one is logged once and grades as identity), mixed by `gradeBlend`. The resolve rounds C to 8-bit sRGB, grades it with exact trilinear interpolation from `texelFetch` (so the identity returns every code unchanged: the 8-bit rounding of the LUT's nodes is always under half a code), then applies the vignette: toward the corners the colour mixes into `vignetteColor`, up to `vignetteStrength` (0: off), from `vignetteInner`, quantised to `vignetteBands` steps with the world-anchored Bayer dither. Palette mode follows. The debug views bypass all three. Tests: strip unpacking and errors; identity LUTs (32³ and 17³, alone and blended) leave the lit scene bit-exact; goldens `grade_warm`, `grade_blend` (weight 0 equals A, the blend lies between A and B per channel), `vignette` (the middle third unchanged, corners darker, nothing lighter, a few steps across the sky); a missing LUT grades as identity. `palette_devart` was regenerated, since the palette dither now starts from the 8-bit colour.

### ✅ M7.3 Time-of-day cycle and environment panel
- **Goal:** sun and moon path, ambient colours and LUT weights from time of day; environment JSON presets; the Environment panel (§9.7, §17).
- **Depends on:** M7.2.
- **Done when:** goldens pass at fixed times; presets round-trip through JSON.
- **Done:** PR #57. The moon (`moonColor`, `moonIntensity`, default 0) stands opposite the sun; `scene::keyLightDirection` / `keyLight` give the sun while it is up and the moon otherwise, and the lighting, translucent and shadow passes use them, so the moon lights and casts silhouettes at night. `Environment::dayMinutes` advances `timeOfDay` every fixed step (0: the clock stands still); `Environment::cycle` holds `TimeKey`s (hour, sky, ground, ambient, sun colour and intensity, moon intensity, grade blend, vignette strength) that `scene::applyCycle` interpolates each step (colours in linear light, wrapping at midnight), so LUT weights follow the hour. Presets: `scene::environmentToJson` / `environmentFromJson` (every field by name, colours as `#rrggbb`, unknown keys refused with their name; a preset is read over a base, so it names only what it changes) and `Engine::loadEnvironment` through the asset folders. The F1 overlay's "Environment panel" checkbox opens the panel: lit, time, day length, noon elevation, light colours and intensities, moon, terrain shadows, banding, grade blend and vignette, and "Save preset" (its JSON in `Engine::savedEnvironment()`). Tests: moon and key light, the clock and its wrap, key interpolation (linear-light colours, across midnight, one key), JSON round trip, partial presets and errors; goldens `cycle_07`, `cycle_12`, `cycle_18`, `cycle_23` from the `tests/fixtures/environment/cycle.json` preset (noon brightest, the moon lights the night), the clock advancing with the simulation.

### ✅ M7.4 Height fog and cloud shadows
- **Goal:** height fog from reconstructed z with noise drift; cloud shadows in the sun term, scrolled by wind (§9.10).
- **Depends on:** M7.3, M6.4.
- **Done when:** goldens pass.
- **Done:** PR #58.
  - New environment fields:
    - wind: `windX`, `windY`
    - fog: `fogDensity` (0 is off), `fogHeight`, `fogMax`, `fogColor`, `fogNoise`, `fogNoiseScale`, `fogBands`
    - clouds: `cloudCover` (0 is off), `cloudStrength`, `cloudHeight`, `cloudScale`, `cloudSoftness`, `cloudSpeed`
  - All of these are in presets and in the Environment panel's Atmosphere section.
  - The new `atmosphere` pass sits after the translucent pass and blends banded, dithered height fog over C. The lighting pass multiplies the sun term by the cloud layer's shadow.
  - Both use the hash-based value noise in `render/noise.glsl`, drifted by `scene::windOffset` over simulation time.
  - Tests:
    - unit tests for fog light and the wind offset wrap
    - goldens `fog` (the low ground fogged, the plateau clear) and `clouds` (patches that only darken)
    - drift with the wind, standing still without it
    - an unlit scene untouched by fog and clouds

### ✅ M7.5 Light shafts and backdrop layers
- **Goal:** authored shaft entities that fade with the sun; parallax backdrop layers at maximum depth (§9.10).
- **Depends on:** M7.3.
- **Done when:** goldens pass.
- **Done:** PR #59.
  - **`LightShaft` component** (`sim/scene/atmosphere.hpp`): a slanted band of light falling onto the entity's foot.
    - Fields: colour, intensity, width, length, slant, noise, bands, `followSun`.
    - The `atmosphere` pass adds it into C. It is strongest high up and fades in at the foot and out at the top.
    - Drifting noise breaks it into streaks, and it is banded with the world-anchored Bayer dither.
    - Surfaces in front of its vertical plane (world x + y) hide it.
    - With `followSun`, it fades with the sun's light and is gone at night.
    - Lit scenes only; up to 32 are visible.
  - **`Backdrop` component:** an image drawn into the G-buffer's background at maximum depth, so it never covers the scene.
    - Fields: image, offset, parallax, scroll, repeat x/y, order, tint.
    - It is unlit like the clear colour, with parallax against the camera and a scroll over simulation time. Holes where alpha is below ½.
    - Up to 8 layers, drawn farthest (lowest order) first.
  - Both are reflected components, so prefabs and Tiled can place them.
  - Tests: goldens `shafts` (only adds light) and `backdrop` (only the background changes, the near layer covers the far one), shafts gone at night unless `followSun` is off, a shaft hidden behind the plateau, parallax rates per layer, reflection.

### ✅ M7.6 Bloom and M7 demo
- **Goal:** threshold and downsample/upsample bloom fed by emissive, with per-sprite emissive strength, and the bloom result banded and dithered on the world grid so halos stay pixel art (§9.5, §9.7); `demo_m7` runs a day/night cycle and ships a `dusk` environment preset tuned to the reference look (§1.2).
- **Depends on:** M7.4, M7.5.
- **Done when:** bloom goldens and palette closure stay green with bloom on. **M7 acceptance met.**
- **Done:** PR #60. **M7 acceptance met.**
  - **Emissive strength:** `Sprite::emissiveStrength` (and `DebugSprite`) travels in `QuadInstance::glow` (0 means 1.0) into E's alpha, as 0–8 in steps of 1/32.
  - **Bloom pass** (pass 8):
    - The source is decode(E) × strength above `bloomThreshold`.
    - It is averaged down to ½, ¼ and ⅛ size, then upsampled back with exact bilinear taps (texelFetch).
    - The result is added into C × `bloomIntensity` (0 is off), banded to `bloomBands` steps of perceived brightness with the world-anchored Bayer dither.
    - Lit scenes only.
  - **`Engine::addSpriteImage`** adds generated art as an in-memory image asset, with an optional emissive map. Its slot can no longer collide with asset loads: `demo_m5` pushed images into `spriteImages()` by hand, so loaded prefab images could overwrite them.
  - **`assets/environments/dusk.json`:** a five-key day cycle (night, dawn, noon, dusk, blue hour) with a muted palette, moon, vignette, low drifting fog, cloud shadows and bloom.
  - **`demo_m7`:** the M5 map with the dusk preset over a four-minute day. It adds torch light pools, a glowing tree that blooms, light shafts and a tree-line backdrop. `--hour H` sets the start time, `--shot FILE` saves a frame, and `--palette` turns on the devart palette.
  - **CI:** `demo_m7 --autopilot --capture-frames` runs a whole day, turns palette mode on and checks palette closure.
  - Tests:
    - golden `bloom`: a banded halo that only adds light
    - emissive strength 0, 1 and 3
    - bloom is off when unlit or at intensity 0
    - palette closure holds with bloom, fog and clouds on
    - emissive strength codes
    - generated image slots

---

## M8 · Living world

Acceptance (§22): a forest-and-river showcase scene.

### ✅ M8.1 Particles
- **Goal:** CPU struct-of-arrays emitters (10k+), 3D motion with gravity, drag and ground collision; pixel or sprite particles, opaque, translucent or emissive (emissive particles feed bloom); ambient emitters bound to the camera area and environment, such as fireflies, pollen and dust motes (§11, §1.2).
- **Depends on:** M5.6, M3.6.
- **Done when:** unit tests of the simulation and a particle golden pass.
- **Done:** PR #62.
  - **`ParticleEmitter` component** (`sim/particles/particles.hpp`, reflected, so prefabs and Tiled place it):
    - Spawning: `rate` per second, a `burst` when it starts, `maxParticles`, lifetime with jitter, a spawn box (`offset` ± `area`) and a velocity with jitter.
    - Motion: gravity along z, drag, a pull toward the environment's wind (`wind`), and with `collide` a bounce off the ground under each particle (the map's floors, z = 0 without a map).
    - Looks: one pixel (`image` = `kParticlePixel`) or an image, optionally `frames` frames of `frameSize` stepped over the life; a colour from `color` to `colorEnd`; `mode` Opaque (lit, in the G-buffer), Translucent (blended far to near, alpha fades) or Emissive (unlit: its tinted texels are its light, and it blooms at `emissiveStrength`).
    - `ambient`: the spawn box follows the view's centre at the emitter's height, and particles that drift out of a box 1.5× as large end (fireflies, pollen, dust). `Scene::viewCentre` is the camera rig's position while it follows something, otherwise the engine's camera.
  - **`ParticlePool`:** struct-of-arrays storage with previous positions for interpolation, stepped by the scene's built-in `particles` system in the Fx phase. Each pool has its own random stream from its entity and `seed`, so particles never shift the scene's Rng, and they are left out of the state hash.
  - **Drawing:** extraction adds a billboard per particle; pixel particles use a white texel the engine places in the atlas when the first pool appears. A new quad flag `kFlagUnlit` (now passed to the shaders as attribute 6) makes the G-buffer write black albedo and the tinted texel as emissive. The debug overlay shows the particle count.
  - `OBSKUR_COMPONENT` now takes up to 32 fields.
  - Tests: 6 unit tests (rate, burst, lifetime and the cap; gravity, drag, wind and bounces; ambient spawning and culling; determinism, the scene's Rng and the state hash; 12k particles in one pool and pool removal; extraction of pixels, frames, modes and colours), golden `particles` (fireflies, sparks and smoke at night with bloom), the same image every run, and emissive particles keeping their colour at night while lit ones take the light.

### ✅ M8.2 Wind field and sway
- **Goal:** the wind field in `sim/fx`; whole-pixel per-row sway in the shader (§11).
- **Depends on:** M8.1.
- **Done when:** a golden shows rows shifted by whole pixels only (texel integrity holds).
- **Done:** PR #63.
  - **Wind field** (`sim/fx/wind.hpp`): pure functions of the environment, place and time, in `det::` maths.
    - `gustAt`: the environment's wind swells and eases by up to ±`windGust` of itself at `windGustHz`, in waves `windGustScale` world units long that roll downwind, so neighbouring trees sway out of step.
    - `windAt`: the mean wind times the gust. Particles with `wind` now follow it.
    - `swayAt`: the wind across the screen (x − y) over `windSway`, the lean per unit of sway.
    - New environment fields `windGust`, `windGustHz`, `windGustScale` and `windSway` (JSON presets and the panel's Atmosphere section).
  - **`Sprite::sway`:** the lean of the top row in pixels per unit of `swayAt`. Extraction packs the lean into bits 16–31 of the quad's flags (1/16 pixel) and pads the rect by it on both sides; the fragment shader shifts each row by round(lean · h²) whole pixels (h is 0 at the bottom row, 1 at the top) and discards what falls outside the image. Culling uses the padded rect.
  - Tests: wind unit tests (gust range, period, waves rolling downwind, sway direction, flag bits, extraction padding); render tests that every row of a swaying tree is the still row shifted by a whole number of pixels (0 at the base, 4 at the top, never decreasing upward) with only the art's colours drawn, and golden `sway` of a row of trees leaning by different amounts in gusts.

### ✅ M8.3 Ground cover and actor bending
- **Goal:** a Tiled ground-cover layer that scatters grass tufts, flowers and pebbles per cell from weighted sets with a seeded, deterministic layout, baked into chunk buffers and swaying with the wind; actors and projectiles bend nearby cover away from them in whole-pixel rows (§11, §1.2).
- **Depends on:** M8.2, M4.4.
- **Done when:** a golden of a scattered meadow is identical across runs and platforms, and a golden shows tufts bent around a standing character with texel integrity intact.
- **Done:** PR #64.
  - **Tiled:** a `GroundCover` tile layer names its item set with `set` (a `.tsj` tileset; each tile is an item with `weight`, `sway` and `bend` properties) and `density` (items per cell, 3). Every painted cell becomes a `CoverCell`; a painted tile's own `density` property scales it, so light and heavy brushes work. Set tilesets join the map's tiles outside the gid range and go into the atlas. The map property `coverSeed` changes the layout.
  - **Scatter** (`buildChunkGeometry`, step 4): each cover cell draws from its own random stream (cell, floor, `coverSeed`): `density` items on average (the fraction is a chance of one more), each item picked by weight, placed in the cell, standing on the surface (holes skip), flipped at random. They are billboard quads baked into the chunk buffers with the terrain.
  - **Sway and bend in the shader:** cover quads carry `kFlagWindSway`, their sway in bits 16–31 and bend in bits 8–15, padded for the most they can lean. The vertex shader works out each tuft's lean per frame from the wind field (the same terms as `fx::swayAt`, from new `QuadView::wind` uniforms) plus a bend away from each nearby actor across the screen (up to the item's `bend` pixels, fading to 0 at the actor's radius, within 16 units of height). Rows then shift by whole pixels as in M8.2.
  - **Actors:** the engine gathers up to 16 benders nearest the view each frame: entities with the new reflected `fx::CoverBender` (radius) and dynamic physics bodies (radius + 12).
  - Tests: scatter unit tests (same layout every build, exact counts at density 3, about half at 0.5, none in holes, weights, a new seed gives a new meadow, flags and padding in the chunk quads); a Tiled test of a `GroundCover` layer with its set, brush densities and the style's items; goldens `meadow` (identical on a second run, only the art's colours) and `meadow_bent` (tufts left of a standing body lean left and right of it lean right, nothing changes far away, only the art's colours); cover swaying right in an east wind.

### ✅ M8.4 Weather
- **Goal:** rain, snow and falling leaves; wetness darkening and specular (§9.10).
- **Depends on:** M8.2.
- **Done when:** goldens pass for each weather type.
- **Done:** PR #65.
  - **Environment:** `rain`, `snow` and `leaves` (0–1 each, any mix), `weatherHeight`, `rainColor`, `snowColor`, `leafColor`, `wetness` (0–1) and `wetSpecular`, in presets and the Environment panel.
  - **Particles** (`sim/fx/weather`): each kind is a built-in ambient emitter whose pool lives in the scene (`Scene::weather()`), not on an entity, so weather never shifts entity ids or the state hash. The spawn box hangs `weatherHeight` over the ground under the view's centre, moved half that toward the camera, and is wide enough for a 320 × 180 view. Rain: 1 × 4 translucent streaks at 220 units/s that start with the wind and end on the ground. Snow: single flakes that drift, swing and settle. Leaves: 2 × 1 leaves that tumble across the screen in the wind, darkening as they age, and settle.
  - **New emitter fields** (any emitter can use them): `pixelSize` (pixel particles draw as a block hanging from their point), `flutter` (a side-to-side swing across the screen, each particle on its own phase) and `dieOnGround`. Particles are stepped by a shared `stepPool`.
  - **Wet ground:** surfaces facing up (by their G-buffer normal) darken by up to 40 % of their albedo in the composite, and glint with banded Blinn specular toward the camera from the sun and every point light. The glint is divided by the darkened albedo, so it reaches the screen in the light's own colour, as off a film of water.
  - Tests: weather unit tests (off by default, one pool per kind, no entities, rain ends on the ground and moves with the wind, snow and leaves settle, the rate follows the intensity, deterministic and out of the state hash, flutter moves only across the screen, die on ground); goldens `weather_rain`, `weather_snow`, `weather_leaves` and `weather_wet` (wet grass darker than dry, and a glint under the lamp).

### ✅ M8.5 Water and reflections
- **Goal:** the water material, animated water tiles, mirrored reflections with ripple, tint and fade (§11, §9.5 pass 5).
- **Depends on:** M8.2.
- **Done when:** reflection goldens pass.
- **Done:** PR #66.
  - **Water material:** a Tiled tile property `water` (`TerrainStyle::TileDraw::water`) marks a tile; its chunk quads carry `kFlagWater`, and their texels write material id 1 (`kMaterialWater`) into A's alpha. Water tiles animate like any tile (§10.4). Water counts as fully wet for the M8.4 glint, with a tighter highlight (power 160), and is never darkened.
  - **Reflective sprites:** `Sprite::reflect` (billboards). Extraction adds a `Layer::Reflection` quad that covers every row the sprite can mirror to: the rect from the mirror of its top row with water at the foot, down `2·reflectDepth` more rows, padded by the ripple. The quad's plane carries the foot's z, the foot row and the top row.
  - **Pass 5, reflections** (between the composite and the translucent pass): drawn onto C only where A holds water. Each pixel reconstructs the water's height from the depth (up to `reflectDepth` below the foot) and mirrors the sprite about it (row r lands on 2·foot row + 1 + 2·(z_foot − z_water) − r), so a hero on a bank above a lower river, or on a bridge, reflects at the right place. The ripple shifts each world-anchored row sideways by round(`rippleAmplitude` · sin(2π(row/`rippleLength` + t·`rippleHz`))) whole pixels. The colour is mixed `reflectTint` of the way into `waterColor`, lit at the foot like translucent quads, and blended at `reflectStrength`, fading by `reflectFade` toward the far end, in eighths.
  - **Environment:** `reflectStrength`, `reflectFade`, `reflectDepth`, `waterColor`, `reflectTint`, `rippleAmplitude`, `rippleLength`, `rippleHz`, in presets and a Water panel section. Later, after the M8 water review: `waterGlint` (the water's normal ripples in drifting noise, so the sun and lamps glint off it in scattered pixels) and `waterSky` (a share of the sky light mirrored over the water, with sparkles).
  - Tests: unit tests for the water flag from Tiled through the chunk quads and for the reflection quad's rect, padding, plane, flip and culling; render tests that a reflection changes only water pixels under its sprite, mirrored (the gaps beside the head land at the far end, the gap between the legs at the near end), that a sprite far from water reflects nowhere, and that the ripple moves rows over time; goldens `reflections` and `reflections_ripple` (evening, with a lamp glinting on the water).

### ✅ M8.6 Palette cycling and swaps
- **Goal:** up to 16 cycled key colours per table; per-entity key-colour swaps (§9.11).
- **Depends on:** M7.1.
- **Done when:** goldens pass at fixed times.
- **Done:** PR #67.
  - **Tables** (`sim/fx/palette`, `Scene::palette()`): up to 15 cycle tables (a ring of up to 16 key colours and `stepSeconds`) and 255 swap tables (up to 16 from → to pairs), 1-based. Every change gets a revision no other table set has had, so the renderer re-uploads exactly when needed.
  - **Use:** `Sprite::cycle` and `Sprite::swap` (reflected), and the Tiled tile property `cycle` (`TerrainStyle::TileDraw::cycle`) for water, lava and waterfall tiles. `QuadInstance` grows to 48 bytes with a `palette` word (cycle table in bits 0–7, swap table in 8–15), read as vertex attribute 7.
  - **Shader:** every quad variant (opaque, depth offset, translucent, reflection) matches the texel's 8-bit sRGB code exactly against the cycle's keys and shows key (i + step) mod n, then applies the swap, before the tint. The step is floor(t / stepSeconds) mod n on the simulation clock, so frames at fixed steps are reproducible. The engine uploads the tables to a 32 × 270 RGBA8 texture.
  - Tests: unit tests for the cycle clock, exact matching, cycle-then-swap order, table indices, caps and revisions, and the bits in sprite and tile quads; goldens `palette_cycle_a` and `palette_cycle_b` (0.15 s and 0.35 s) in which every lava and hero texel equals the CPU reference, the rim never changes and the pond shimmers; sprites without tables draw as authored.

### ✅ M8.7 Occlusion reveal
- **Goal:** dither out `revealable` pixels nearer than the focus entity within a radius (§4.6).
- **Depends on:** M5.8.
- **Done when:** a golden of the player behind a canopy passes.
- **Done:** PR #68.
  - **Flags:** `Sprite::reveal` and the Tiled tile property `reveal` (`TerrainStyle::TileDraw::reveal`) set `kFlagReveal` on the quad.
  - **Focus:** the reflected `fx::RevealFocus` component (radius, height, strength, enabled). The enabled one with the lowest entity id is the focus. Each frame the engine passes its interpolated foot's screen point, raised by `height`, and its nearness to the G-buffer pass.
  - **Shader:** flagged opaque texels nearer than the focus and within `radius` of that point are discarded where a world-anchored 4 × 4 Bayer threshold is below `strength` (fading to 0 over the outer 40 % of the circle). This is a screen door, not a hole, and the G-buffer alpha stays binary.
  - Tests: golden `reveal`. A canopy in front of the hero hides them completely without the focus, and shows them with it. Only canopy pixels inside the circle change. A canopy behind the hero that overlaps the circle stays intact. The middle of the circle keeps exactly a quarter of the canopy.

### ✅ M8.8 Zones and showcase scene
- **Goal:** zones from Tiled blending environment overrides by priority and fade distance (§10.5); the forest-and-river showcase, which includes a dusk courtyard built to the reference look (§1.2): a ruined chapel wall with a flickering torch, a glowing tree with its light pool, diagonal fences, stones and pots to walk behind and in front of, a raised stone ledge in the foreground, scattered grass and fireflies.
- **Depends on:** M8.4, M8.5, M8.6, M8.7.
- **Done when:** walking into a zone blends light and grading smoothly in the showcase, and a screenshot of the dusk courtyard at the reference resolution is committed next to the reference checklist in §1.2. **M8 acceptance met.**
- **Done:** PR #69.
  - **Zones:** `scene::Zone` (polygon, priority, fade, overrides as preset JSON), `zoneWeight` (smoothstep over the fade) and `zonedEnvironment`, which blends each zone in priority order with the new `blendEnvironment`. The scene keeps the zoned environment next to the base and updates it each step and each frame at the followed entity's foot; rendering, weather and particles use it.
  - **Tiled:** `Zones` object layers (rectangles, ellipses, polygons) with `priority`, `fade`, an optional `environment` preset and any environment field by name (`mapZones`). Zones whose overrides do not parse are logged and skipped.
  - **Showcase:** `demo_m8` on `assets/maps/demo_m8` (written by `make_demo_m8.py`): a forest of swaying, revealing trees with falling leaves, a reflecting river whose ripples travel downstream (a tile animation per cell over a depth-shaded base, faster mid-stream, crests shimmering with the palette cycle), and the dusk courtyard. `--autopilot` walks from the forest into the courtyard and checks that the grading blends from 0 to 1 in steps under 0.05 (CI runs it); `--shot` writes `docs/images/dusk_courtyard.png`.

---

## M9 · Game layer

Acceptance (§22): title screen → options (rebinding, audio) → a walkable scene with music, fully gamepad-navigable.

### ✅ M9.1 Audio core
- **Goal:** pin miniaudio; buses, a lock-free command queue, `AudioSource` with spatial playback relative to the camera (§11).
- **Depends on:** M3.2.
- **Done when:** unit tests of the command queue pass; sounds play spatially in a demo.
- **Done:** PR #73.
  - **Dependency:** miniaudio 0.11.26, built with stb_vorbis as `obskur_miniaudio` (WAV, FLAC, MP3, OGG; no encoders). `obskur_audio` (`audio/`) is the only module that sees it.
  - **Queue:** `SpscQueue<T, N>` (`core/spsc_queue.hpp`), a bounded lock-free single-producer single-consumer ring.
  - **Engine:** `audio::AudioEngine`: one `ma_engine` with the buses sfx, music, ambience and ui as sound groups under the master. Commands (`Play`, `Stop`, `Move`, `SetVoiceVolume`, `SetBusVolume`, `SetMasterVolume`, `SetListener`) go through the queue; `pump()` applies them and releases finished one-shots. Without a device (`--mute`, hidden windows, or no device to open) it runs silent, and `render()` mixes frames on demand for tests.
  - **Space:** `audioSpace` maps the world to screen-aligned audio space (x − y across, (x + y)/2 down, z up), with the listener facing up the screen. Spatial voices fade linearly from `minDistance` to `maxDistance`.
  - **Component:** `AudioSource` (sound, bus, volume, pitch, loop, playing, spatial, minDistance, maxDistance), reflected, with `sound` as an asset field. Prefabs load `.wav`, `.flac`, `.mp3` and `.ogg` as `assets::SoundFile`. `audio::AudioSystem` syncs the sources to voices every frame, and the Engine hears them at the camera's focus.
  - **Demo:** `demo_m8` plays the river (three sources along its bed, each at its own pitch, on the ambience bus) and the torch's crackle, generated by `make_demo_m8.py`. The autopilot's acceptance requires all four voices.
  - Tests: queue order, wrap-around and a two-thread transfer; bus and master volume; left/right panning and distance fade, measured by mixing headless; one-shot release; the system starting, moving, stopping and restarting sources.

### ✅ M9.2 Music, ambience and reverb
- **Goal:** streamed music with crossfade, ambience beds by zone, low-pass for indoors, a Freeverb-style reverb node per zone (§11).
- **Depends on:** M9.1, M8.8.
- **Done when:** walking between zones crossfades ambience and reverb.
- **Done:** PR #74.
  - **Environment:** new fields `ambience`, `ambienceVolume`, `music`, `musicVolume`, `musicFade`, `muffle`, `reverb`, `reverbRoom`, `reverbDamping`, so presets and zones set them by name; a Sound section in the debug panel edits them.
  - **Mix by zone:** `zonedMix(field)` returns each name a field takes with its weight (the base and every zone that overrides it), so beds blend instead of switching at the edge.
  - **Engine:** the sfx and ambience buses pass through a `ma_lpf_node` (muffle: 20 kHz down to 600 Hz on a log scale) and a custom Freeverb node (`audio/reverb.hpp`) before the endpoint; music and UI stay dry. New commands `SetMuffle` and `SetReverb`.
  - **Soundscape:** `audio::Soundscape` plays the beds at their zone weights (eased at 4/s), crossfades music to the strongest zoned track over `musicFade` seconds, and sends muffle and reverb when they change. Music streams from the decoded file like any voice.
  - **Demo:** `demo_m8` gets a forest bed (wind and birds), a courtyard bed (a low hum and drips) with a stone reverb, and a soft plucked loop as music, all generated by `make_demo_m8.py`. The autopilot's acceptance requires the forest bed to fade out and the courtyard's in, the reverb to reach 0.35, each in small steps, and the music to play.
  - Tests: reverb tail and pass-through, muffle cutting high frequencies in the mix, `zonedMix` weights, and the soundscape crossfading beds and music between zones.

### ✅ M9.3 Pixel UI drawing and fonts
- **Goal:** the UI target, BMFont and grid fonts with kerning, 9-slice panels, icons and bars, anchor/margin/stack layout helpers (§12).
- **Depends on:** M5.8.
- **Done when:** UI goldens pass, and the UI stays pixel-locked with the smooth camera.
- **Done:** PR #75.
  - **Module:** `obskur_ui` (`ui/`), headless: `Font` with `parseBmFont` (AngelCode text `.fnt`) and `parseGridFont` (a JSON description of an image of equal cells; advances measured from the art), kerning pairs, UTF-8 text layout on whole pixels; `DrawList` with rectangles, frames, images and icons, 9-slices (corners kept, edges and centre stretched by whole texels, borders squeezed when too small), bars (filled to the nearest pixel in four directions) and text, also anchored in a rectangle; layout helpers `anchored`, `inset` with `Margin`, and `Stack`.
  - **Stock font:** `assets/ui/pixel5x7.png` and `.json`, a proportional 5×7 font for ASCII 32–126 with descenders and a small kerning table, drawn by `assets/ui/make_font.py`.
  - **Rendering:** `render::UiRenderer` draws the list into a UI target the view's size (cleared transparent), unlit, one instanced draw per run of quads with the same texture, texels fetched with integer maths, premultiplied alpha. `Output::overlay` lays it over the window at the world's integer scale (sharp-bilinear for fit) with no camera shift.
  - **Engine:** `Engine::ui()` (the list, kept until the game clears it), `uiTexture(image)`, `uiFont(path)` (cached; `.fnt` or grid `.json` through the VFS), `defaultUiFont()`, and `lastUi()` for goldens.
  - Tests: layout anchors, margins and stacks; BMFont parsing, kerning and line layout; grid font measuring; the stock font's coverage; UTF-8 decoding; 9-slice, squeezed 9-slice, bar and frame geometry. Render: the `ui_hud` golden (a dialogue panel, two lines of text, a heart icon, a health bar and an anchored title) with exact corner texels and blending checks in the 2× window; and the UI staying identical in the window while the smooth camera moves the world by quarter texels at 4×.

### ✅ M9.4 Rich text and typewriter
- **Goal:** colour, icon and wave markup; typewriter reveal with per-character events for blips (§12).
- **Depends on:** M9.3.
- **Done when:** goldens at fixed steps pass.
- **Done:** PR #76.
  - **Markup** (`ui/rich_text.hpp`): `[c=#rrggbb(aa)]…[/c]` (nested), `[wave]` or `[wave=amplitude]…[/wave]`, `[icon=name]` from an `IconSet`, `[pause=ms]` for the typewriter, and `[[` for a literal bracket. Unknown or malformed tags stay as text.
  - **Layout:** `layoutRichText` wraps at spaces to a width (the space at a break is swallowed; a word wider than the width keeps its line), applies kerning, and sits icons on the baseline. `drawRichText` draws the first `visible` characters and moves waving ones by whole pixels from a time in seconds (one cycle per 0.9 s, an eighth of a cycle per character), so frames depend only on the step count.
  - **Typewriter:** reveals at `charsPerSecond`, waits longer after `.!?` and `,;:` at the end of a clause and for `[pause]`, can `finish()` at once, and `update(dt)` returns an event for every character revealed (blips). Fixed steps reveal the same as one long step.
  - Tests: markup parsing (nesting, icons, pauses, escapes, malformed tags), wrapping and icon placement, wave offsets, and the typewriter's timing and events. Render: the `ui_typewriter_40` and `ui_typewriter_240` goldens of a dialogue box with a coloured name, a waving word and an inline icon, typed at 30 characters a second.

### ✅ M9.5 Widget toolkit and focus navigation
- **Goal:** the headless `obskur_ui` target: widget tree (panel, label, image, button, toggle, slider, list, grid, tabs, scroll view, modal), whole-pixel layout, focus graph with spatial neighbours for gamepad and keyboard plus mouse hover, JSON themes, screen and modal stack; `render` draws it through extraction (§12, D20).
- **Depends on:** M9.4, M3.4.
- **Done when:** headless tests drive focus through a grid and nested tabs with synthetic input; a themed menu golden passes.
- **Done:** PR #77.
  - **Widgets** (`ui/widgets.hpp`): `Widget` (id, visible, enabled, fixed size, explicit neighbours by id); `Container`/`Panel` with vertical, horizontal or grid flow, padding, gap, alignment, stretch and a themed background; `Label` (rich text), `ImageBox`, `Button`, `Toggle`, `Slider` (left/right and clicks change it, snapped to its step); `ScrollView` (a list that scrolls to keep focus in view, draws only whole items and a 1-pixel scroll bar); `Tabs` (focusable headers, focusing one shows its page; tabs nest). Widgets measure and lay out in whole pixels and extract into the `DrawList`.
  - **Focus and screens** (`ui/screen.hpp`): spatial neighbours from the widgets' rectangles (in line first, nearest, then wrapping along the row or column), explicit neighbours override; only reachable widgets (visible, enabled, on shown pages) take focus, and focusing a hidden one switches tabs and scrolls. `UiStack` pushes and pops `Screen`s: a modal draws over the dimmed screens below and takes the input, each screen remembers its focus, cancel pops (or calls `onCancel`), `worldPaused()` reports screens that pause the world. Mouse hover focuses and a click activates. `NavRepeat` repeats held directions; `uiInputFrom` reads the action map (`move`, `interact`, `pause`, `tab_prev`, `tab_next` by default).
  - **Themes** (`ui/theme.hpp`): JSON with font, colours, 9-slices, icons and sounds; missing slices fall back to flat colours. The stock theme `assets/ui/theme.json` and `theme.png` (drawn by `make_theme.py`) is a dusk palette with gold focus edges. `Engine::loadUiTheme` resolves it through the VFS; `UiStack::sounds()` names the move, confirm and cancel sounds and `Engine::playUiSounds` plays them on the UI bus.
  - Tests: container, grid and button layout; focus through a 4×3 grid with wrapping, disabled slots and explicit neighbours; focus through nested tabs with sliders and toggles and shoulder input; a scrolling list; screens, a modal, cancel and remembered focus; mouse hover and clicks; theme parsing and resolving; held-direction repeat. Render: the `ui_menu` and `ui_menu_modal` goldens of a themed options menu driven by synthetic input.

### ✅ M9.6 Scene stack, transitions and tweens
- **Goal:** the scene stack with overlay scenes, fade and dither-dissolve transitions, spawn points; property tweens through meta (§7.5, §11).
- **Depends on:** M9.5.
- **Done when:** a pause overlay freezes the world but not the UI; transition goldens pass at fixed steps.
- **Done:** PR #78.
  - **Overlays:** the Engine owns a `ui::UiStack` (`Engine::uiStack()`) over the scene. While it has a screen, each fixed step it reads the step's input through the action map (the world then sees none), plays its theme's sounds and is drawn over the HUD in the UI target; the stock theme loads on first use (`setUiTheme` replaces it). A screen with `pausesWorld` stops the scene's steps (systems, physics, the world clock, scene tweens), while the UI, `uiTweens()` and transitions run on.
  - **Transitions:** `Engine::transition({kind, seconds, colour}, midpoint)`: `Fade` and `Dither` (a 4×4 Bayer pattern, locked to the UI's pixels) cover the view to a colour, run `midpoint` at the start of the next fixed step while fully covered (switch the scene, load a map, move the player), then uncover; `Dissolve` keeps a snapshot of the current frame, runs `midpoint`, and dither-dissolves from the snapshot to the new scene. They draw in the UI target between the HUD and the menus, on fixed steps.
  - **Spawn points:** Tiled objects of class `Spawn` in an Entities layer become `MapInstance::spawns` (name and position on the ground of their floor); `Engine::spawnPoint(name)` and `placeAtSpawn(entity, name)` use them.
  - **Tweens** (`sim/scene/tween.hpp`): `Tweens::field(entity, "Component", "field", to, {seconds, ease, delay, repeat, onDone})` eases any reflected float, int, vec2/3/4, ivec2 or u8vec4 field through meta from its value when the tween starts; `value(float*, ...)` tweens plain values. Eases: linear, quad and cubic in/out/in-out, out-back, step; repeats: once, loop, ping-pong. `Scene::tweens()` runs at the end of each step; tweens on a vanished entity end quietly.
  - Tests: easing curves; field tweens of Transform and Sprite tint with delays and completion; plain values with loop and ping-pong; cancelling; spawn points from the fixture map. Render: a pause screen driven by key presses keeps the world (steps, tweens, the frame) frozen while focus moves and a UI tween finishes, then cancel resumes it (`pause_overlay` golden); the `transition_fade`, `transition_dither` and `transition_dissolve` goldens at fixed steps, the midpoint running once at the halfway step (or at once for a dissolve) and the final frame equal to the new scene.

### ✅ M9.7 Options, title flow and M9 demo
- **Goal:** settings stored in the preference path (audio bus volumes, window and scale mode, vsync, input rebinding with conflict detection); a title screen and options screen built with the toolkit; `demo_m9` goes from title into a walkable scene with music and ambience.
- **Depends on:** M9.2, M9.6.
- **Done when:** the demo is fully usable with a gamepad only, and rebinding survives a restart. **M9 acceptance met.**
- **Done:** PR #79. `Settings` (bus volumes, scale mode, fullscreen, vsync) and the bindings live as `settings.json` and `bindings.json` in the preference path (`--pref-path` overrides it); `input/rebind` gives each slot one keyboard and one gamepad control and swaps conflicts; `pushOptionsScreen` is the stock options screen (Sound, Video, Controls with a rebinding prompt). `demo_m9 --autopilot` drives title, options, rebinding, play and pause with a gamepad only, and `--check-restart` confirms the rebinding after a restart (CI runs both). **M9 acceptance met.**

---

## M10 · Editor and scripting

Acceptance (§22): the M9 demo's door and a cutscene run in Lua and hot-reload; every engine panel in §17 exists.

### ✅ M10.1 Editor shell, viewport and picking
- **Goal:** docking layout, viewport panel rendering the game to a texture, CPU picking via alpha bitmasks, console with filters (§17, §9.12).
- **Depends on:** M9.7.
- **Done when:** clicking a sprite selects the right entity, tested on overlapping sprites.
- **Done:** PR #80. Extraction records each sprite quad's entity; `render::pickSprite` tests them at a pixel against the atlas alpha masks and nearness planes (terrain in front hides them), behind `Engine::pickEntity`. The F1 editor lays out a dockspace with a Viewport panel (the low-resolution target at an integer scale; a click selects, the selection is outlined) and a Console panel (the log history with level and text filters). A render test checks that the pick agrees with the drawn sprite at every pixel of a frame of overlapping sprites with holes.

### ✅ M10.2 Entities and inspector
- **Goal:** filterable entity list, spawn from prefab, live meta-driven inspector, save back to prefab or environment JSON (§17).
- **Depends on:** M10.1.
- **Done when:** edits apply live and round-trip through the saved JSON.
- **Done:** PR #81. `sim/scene/inspect` reads any entity's registered components into prefab field values with an edit widget per field, sets one field at a time through the component's emplace function, and writes an entity back out as prefab JSON (asset paths relative to the file); a `Name` component labels entities (Tiled object names fill it). The Entities panel filters by name, id and component, spawns a prefab file at the view's centre and deletes; the Inspector edits every field live and saves the selection as a prefab; the Environment panel's Save preset writes back to the preset file. A render test edits a spawned prefab, sees the edit in the frame, saves it, spawns the saved file and gets the same values; the same for an environment preset.

### ✅ M10.3 Remaining engine panels
- **Goal:** Lights, Physics, Assets and Profiler panels, consolidating the debug panels added in earlier milestones (§17).
- **Depends on:** M10.2.
- **Done when:** every engine panel in the §17 table exists.
- **Done:** PR #82. The F1 stats window shrinks to the frame rate, the frame-time graph and a switch per panel; its old sections become the Render panel (GL objects, output, camera, atlas, batcher, passes, buffer view) and the Profiler panel (steps per frame and the last step's time per phase and system, measured by the scheduler). New: Lights (every light with mute, solo and radius gizmos), Physics (counts, the z-span draw, the selection's body) and Assets (type, state and references of every live asset, reload, failed ones listed first). A render test opens each of the ten §17 engine panels and checks it drew.

### ✅ M10.4 Lua runtime
- **Goal:** pin Lua 5.4.9 and sol2 3.5.0 behind `OBSKUR_SCRIPTING`; sandboxed libraries; `Script` component with lifecycle callbacks; seeded `math.random` (§14).
- **Depends on:** M9.7.
- **Done when:** binding tests pass; `io` and `os` are unreachable.
- **Done:** PR #83. Lua 5.4.9 and sol2 3.5.0 are fetched and built as `obskur_lua` and `obskur_sol2` behind `OBSKUR_SCRIPTING` (on by default). `script::LuaRuntime` opens only base, coroutine, string, table, math and utf8, removes `dofile`, `loadfile` and `string.dump`, allows only text chunks in `load`, sends `print` to the log, seeds `math.random`, and stops a chunk or callback after an instruction budget. `script::ScriptHost` runs the `Script` component: each script gets its own environment, with `on_spawn`, `on_update(self, dt)` and `on_destroy` called in the Script phase; a failing script logs once and stops. Unit tests show that `io`, `os`, `package` and `debug` are unreachable, that random sequences repeat for a seed, that a runaway loop is stopped, and the callback order for two entities.

### ✅ M10.5 Bindings and coroutines
- **Goal:** entity handles, component access through meta, spawn and destroy, events, scene, input, audio and `ui`; the coroutine scheduler with `wait`, `wait_until`, `say` and `move_to` (§14).
- **Depends on:** M10.4.
- **Done when:** a scripted cutscene test runs deterministically under `Engine::step`.
- **Done:** PR #84. Scripts get entity handles (`self`, `entity(id)`, `spawn`, `find`) with methods and component fields through meta (`e.Transform.x`, `e.Light.radius = 40`), `input`, `audio.play`, `scene.change` (a fade to another map, the player at a spawn), `scene.step`, and `events.emit` delivered to `on_event` in the next step. Every callback runs as a coroutine resumed once per fixed step, with `wait`, `wait_steps`, `wait_until`, `say` (a line in a box along the bottom of the view) and `move_to`; `start` runs more coroutines, and `ScriptHost::startChunk` runs one owned by no entity. Unit tests cover handles, meta access, spawning and the order of waits, events and side coroutines; a render test runs a cutscene twice under `Engine::step` and gets the same frames step for step. The `ui` module waits for the HUD screens of M12.9.

### ✅ M10.6 Script hot reload, REPL and M10 demo
- **Goal:** chunk hot reload keeping state; Lua REPL in the console; the M9 demo's door and an intro cutscene written in Lua.
- **Depends on:** M10.3, M10.5.
- **Done when:** editing the door script changes behaviour without a restart. **M10 acceptance met.**
- **Done:** PR #85. An edited script file runs again in its instance's environment when `Engine::pollHotReload` sees it change: state written as `x = x or 0` survives, the new functions take over at their next call, `on_reload(self)` follows, and a broken edit leaves the running version. The Console panel has a Lua line (expressions print their values; statements may wait). Scripts hear `on_trigger_enter` and `on_trigger_exit`. demo_m9 gains the chapel door (`scripts/demo_m9/door.lua`: the doorway lights up and greets the hero) and an intro cutscene (`intro.lua`); its gamepad autopilot checks both. A render test edits the door script while the engine runs and sees the new greeting and glow, with the visit count kept.
- **Demo (added in PR #101):** `demo_m10` starts straight into play on the dusk river with the Lua intro and chapel door of demo_m9; edit the scripts while it runs. Its `--autopilot` checks the intro, the door's greeting and glow and a console line (CI runs it).

---

## M11 · Game projects and data

Acceptance (§22): a project from the template runs in `obskur_player`; records hot-reload and validate in CI; the locale switches live.

### ✅ M11.1 Project layout and `obskur_player`
- **Goal:** `game.json` manifest; `obskur_player <project>` mounting the project over the engine's built-in assets in the VFS; start map and spawn from the manifest; optional `native/` game module with one entry function and a generated CMake target (§16.1, §16.2, D16).
- **Depends on:** M10.6.
- **Done when:** a minimal project folder (one map, one player prefab, one Lua script) runs in the player with no C++; a second project with a native module runs in its own player build in CI.
- **Done:** PR #86. `game.json` (title, version, resolution, start map and spawn, player prefab, prefab folder, environment, start script) is read by `parseManifest`; `startProject` loads the map, places the player at the spawn (spawning the prefab when the map has none), adds the stock player control and camera follow, and runs the start script. `obskur_player <project>` mounts the engine's assets and the project over them. `obskur_add_game_player` (cmake/ObskurGame.cmake) builds a project's own player with its native module, whose entry function `obskur_game_module(GameModule&)` registers components and adds systems. CI runs `tests/projects/minimal` (a map, a player prefab and Lua, no C++) in `obskur_player` and `tests/projects/native` (a `Spin` component and system its Lua reads through meta) in `native_player`; a render test starts the minimal project and walks its player.

### ✅ M11.2 Record registry
- **Goal:** `OBSKUR_RECORD`, loading `data/<type>/*.json`, stable ids, typed `Ref<T>`, record inheritance, errors with file and line, hot reload (§15.2, D17).
- **Depends on:** M11.1.
- **Done when:** unit tests cover loading, inheritance, dangling references, duplicate ids and reload of a changed file.
- **Done:** PR #87. `OBSKUR_RECORD(Type, fields…)` declares a record type like a component; `data::Records::registerType<T>("items")` gives it a folder, and `load` reads every `data/items/*.json` (any number of records per file, keyed by stable id) through the VFS. Fields go through `entt::meta` as prefab fields do; `Ref<T>` fields hold an id and are checked once everything is loaded; `"base"` inherits another record's fields, through chains, with loops reported. Every problem is an issue with file and line (bad JSON, unknown fields, values that do not fit, duplicate ids with the first one's place, missing bases, dangling references); the other records still load. `reloadChanged` loads again when a record file changed, appeared or vanished. `Vfs::list` lists a folder across mounts.

### ✅ M11.3 World state and persistent ids
- **Goal:** typed flags, variables and counters with change events; `PersistentId` from Tiled object ids; per-map deltas (removed, changed fields, spawned) applied on map load; the world clock (§15.1, §7.5).
- **Depends on:** M11.2.
- **Done when:** a test removes an object, reloads the map and finds it still gone; Lua reads and writes flags.
- **Done:** PR #88. `rpg::WorldState` (the new `obskur_rpg` library) keeps flags, integers, numbers, text and counters under dotted keys and calls its listeners with every change; per-map deltas keyed by `PersistentId` record objects removed for good, component fields changed (`setPersistentField`) and prefabs spawned to stay; the world clock counts play time over the world's fixed steps; everything round-trips JSON. `Engine::world()` applies a map's deltas each time `loadMap` spawns it. Lua gets the `world` module (`flag`, `set_flag`, `get`, `set`, `add`, `time`) and `e:remove_for_good()`. A render test removes the sample project's beacon, loads the map again and finds it still gone, with a changed field and a persistent spawn kept.

### ✅ M11.4 String tables and locales
- **Goal:** CSV string tables cooked by `obskur_cook strings`, `tr(key)` in C++, Lua and UI, live locale switching, per-locale font sets, missing-key report (§15.13, D22).
- **Depends on:** M11.2.
- **Done when:** switching locale in the options screen updates all visible text; tests cover missing keys and fallback.
- **Done:** PR #89. `data::Strings` reads every `strings/*.csv` (a key column and one column per locale; quoted cells, line breaks and comment lines), cooked `strings/<locale>.json` files and `strings/locales.json` (display names and a UI font per locale). `tr(key)` gives the current locale's text, then the fallback locale's, then the key, which joins the missing-key report; `{name}` placeholders are filled from arguments. Text written `@key` in widgets and in `say` lines is a key, looked up at every layout, so the options screen's new Language tab switches every visible label at once; the choice is kept in the settings. The German locale names `ui/pixel5x7_latin1.json` (the stock font plus Latin-1 letters), and the engine warns when a locale's font lacks characters its text uses. Lua gets `tr(key, {name = …})` and `locale.get/set/list`. `obskur_cook strings` reports table problems with file and line, empty cells, missing keys (`@key`, `tr("key")` and Ink `#id:` tags in the scanned folders) and unused keys, and writes the cooked JSON; CI checks the engine's own table with it. Unit tests cover parsing, fallback, missing keys, reload and the cook report; a render test switches the options screen to German and finds it still German after a restart.

### ✅ M11.5 Database editor
- **Goal:** the Database panel: table and form views generated from record metadata, search, create, duplicate, inherit, reference pickers, inline validation, save back to JSON (§17).
- **Depends on:** M11.3, M11.4.
- **Done when:** a record created in the panel round-trips through its JSON file byte-for-byte on a second save.
- **Done:** PR #90. `data::RecordDb` is the panel's model, free of ImGui: it edits the record files themselves, so a record keeps only the fields it sets, its base stays a base and records keep their order. It lists a type's records with search (id, base or any field's text), reads a field's value through the base chain and the type's defaults, and creates, duplicates, inherits, deletes, sets and resets fields and bases; `validate()` loads the unsaved documents through a copy of the registry (`Records::load` takes a `RecordSource`) and keeps the issues per record, and `save()` writes the changed files and loads the registry again. `Records::types()` describes each type's fields (widget, default, reference target). The Database panel shows a type as a table (inherited values dimmed, records with problems in red) and as a form (base picker, a widget per field, reference pickers listing the target type's ids, reset to inherit, the field's problems under it), with New, Duplicate, Inherit, Delete and Save. `Engine::records()` holds the game's records; `pollHotReload` reloads changed record files. Unit tests cover the model and a record created, saved, opened again and saved again byte for byte; a render test edits records through the engine and draws the panel.

### ✅ M11.6 Validation, project template and M11 demo
- **Goal:** `obskur_cook validate` (records, references, assets, string keys); `obskur_cook new` creating a project from `templates/project/`; the template's own CI workflow (§16.3, §16.5).
- **Depends on:** M11.5.
- **Done when:** engine CI creates a project from the template, validates it and runs it headless for N steps; a deliberately broken reference fails validation. **M11 acceptance met.**
- **Done:** PR #91. `obskur_cook validate <project>` mounts the engine's assets under the project, as the player does, and checks `game.json` and the map, spawn, prefab, environment and script it names; that every map parses and every Entities object class has a prefab; that every prefab parses and every file it names exists; that every Lua script compiles; that records are JSON objects of records with unique ids and bases that exist and do not loop (with registered types, every field and reference too); and that string tables load and every key the project uses exists. Each problem comes with file and line. `obskur_cook new <folder> [--title]` copies `templates/project/`: a map with a spawn and a beacon, a player prefab, Lua scripts, a string table (English and German), sample item records, a README and the project's own GitHub Actions workflow (build the engine's tools, validate, run headless). `parseManifest` moved to `obskur_sim` so the cook tool reads `game.json`. Engine CI creates a project from the template, validates it and the two sample projects, runs it for 300 steps, and checks that a copy with a broken record base fails validation; unit tests break six kinds of reference and find each with its place. M11 acceptance met: a project from the template runs in `obskur_player`, records hot-reload (`Engine::pollHotReload`) and validate in CI, and the locale switches live.
- **Demo (added in PR #101):** `demo_m11` runs the project template as a game, through `playerMain` with a small native module; F2 switches between English and German. Its `--autopilot` reads the welcome sign in both languages (CI runs it).

---

## M12 · Characters, items and combat

Acceptance (§22): an arena demo where the player fights, loots and equips gear; RPG rule suites green; a recorded fight replays to identical hashes.

### ✅ M12.1 Stats, modifiers and levels
- **Goal:** `Stat` and `LevelCurve` records; the deterministic formula language; modifier stacks with sources and durations; `Health` and resources; levels and experience (§15.3).
- **Depends on:** M11.6.
- **Done when:** unit tests cover formulas, modifier ordering, caching and level-ups.
- **Done:** PR #92. New library code in `obskur_rpg` (`rpg/stats/`). `Formula` compiles a small expression language once (numbers, names, `+ - * / ^`, unary minus, `min max floor ceil round abs clamp`) to postfix code; errors give the column; division by zero and non-finite results give 0, and whole powers multiply, so results match on every compiler. `StatDef` (folder `stats/`, a fixed `value` or a `formula` over other stats and `level`, min, max, `resource`, `deathAtZero`), `LevelCurve` (`levels/`, an xp formula over `level`, max level) and `ActorClass` (`classes/`, curve and per-level growth) are records. `StatSheet` orders formulas and rejects unknown names, duplicates and loops. `StatBlock` holds bases, level, experience, modifier stacks (`(value + Σflat)·(1 + Σ%)·Πmul`, clamped) with sources and durations, cached values recomputed only along the dirty chain, and current values for resources; a death resource reaching zero calls `onDepleted` and the `stats` system (Gameplay phase) ticks durations and sends `Died`. Unit tests cover formula precedence, functions and errors, sheet errors, modifier order and clamping, caching, durations, resources and death, level-ups with growth, and loading the records.

### ✅ M12.2 Status effects
- **Goal:** `StatusEffect` records with duration, ticks, stacking rules, flags, immunities and visual hooks (tint, palette swap, emitter, icon) (§15.3).
- **Depends on:** M12.1.
- **Done when:** unit tests cover each stacking rule, damage over time and immunity.
- **Done:** PR #93. `StatusEffectDef` records (folder `statuses/`): duration (0: until removed), `tickStat`/`tickAmount`/`tickInterval` for damage or healing over time per stack, `stacking` (refresh, stack up to `maxStacks`, ignore), per-stack `modifiers` written `"speed *1.5, attack +10%, def -2"`, `flags`, `tags`, `immunities` it grants while active (cleansing what they match on apply), and visual hooks `tint`, `palette`, `emitter`, `icon`. `StatusLibrary` checks every def against the stat sheet. The `Statuses` component (`StatusEffects`) applies effects to the actor's `StatBlock` under the source `status:<id>`, holds permanent immunities by tag or id, answers flags and combined visuals (tints multiplied, latest palette, emitters and icons in order), and the `status` system ticks it and sends `StatusEnded`; a tick on the expiry still lands. Unit tests cover each stacking rule, damage and healing over time (and death from it), permanent and granted immunity by tag, visuals, library errors and loading the records into a running scene.

### ✅ M12.3 Player controller and interaction
- **Goal:** the RPG player controller (move, jump with buffering and coyote time, interact); `Interactable` with range, height and facing; the HUD prompt; stock door, sign and lever prefabs (§15.5, §15.12).
- **Depends on:** M12.1.
- **Done when:** tests pick the right interactable among several at different heights; the template's door uses it.
- **Done:** PR #94. `rpg/actors/controller.*`: `PlayerController` moves the body from the screen-space move axis, jumps with a 0.12 s buffer and 0.1 s coyote time, and keeps the interactable it would use as `focus` (in range, at a compatible height, in front, nearest towards straight ahead); `interact` sends `Interacted`, scripts get `on_interact(self, actor)`, and the HUD shows the interact key and the target's prompt. `stunned` and `rooted` status flags stop it. Stock `Door`, `Sign` and `Lever` prefabs, scripts and sprites ship in the engine's assets, with prompts in the engine's string table. The template's player uses `PlayerController`, and its map has a door up to the terrace and a welcome sign. Lua gained `scene.spawn_point`; `e:teleport` now moves physics bodies (it left them behind before). Unit tests pick among interactables at different heights, ranges and facings, and cover coyote time, jump buffering, Interacted and the status flags; a render test drives the template: the door takes the player to the terrace, the sign speaks and a lever sets its world flag.

### ✅ M12.4 Items, inventory and loot
- **Goal:** `Item` and `LootTable` records; inventories and containers; currency; pickups with a 3D pop and magnet; chests; use effects (§15.4).
- **Depends on:** M12.2, M12.3.
- **Done when:** unit tests cover stacking, loot rolls with a fixed seed, and chest state persisting through world-state deltas.
- **Done:** PR #95. `rpg/items/items.*`: `ItemDef` records (`items/`: name, description, icon, category, stack size, value, `use` steps `heal|damage <stat> <n>; status <id>; cure <tag>; event <name>`, equipment slot and modifiers) and `LootTableDef` records (`loot/`: rolls, weighted `entries` with counts, level ranges, nested `table:` and `nothing`, and `guaranteed` drops), checked by `ItemLibrary` (references, loops, stats and statuses). Rolls use the seeded `Rng`. `Inventory` (also a component) stacks into existing stacks, then free slots, keeps currencies in an unlimited purse and round-trips JSON; `useItem` runs an item's steps and spends one. `Chest` (fixed `items`, a `loot` table, a level) opens on `Interacted`, fills the opener's inventory, pops what does not fit as pickups and, with a `PersistentId`, records `opened` in the world state. `Pickup`s pop out in a 3D arc, land, and fly to the nearest collector in reach (not one on a ledge above). `ItemSystems` adds the `items` system and sends `ChestOpened` and `PickedUp`. Unit tests cover stacking and the purse, use effects, loot with fixed seeds and level ranges, library errors, chest state through a saved and restored world state, and the pickup arc and magnet.

### ✅ M12.5 Equipment and sprite layers
- **Goal:** equipment slots with stat modifiers and granted abilities; layered character sprites sharing one animation timeline and depth with a stable sub-order; palette-swap variants (§15.4).
- **Depends on:** M12.4.
- **Done when:** goldens of a character with armour and weapon layers pass in all four directions; equip and unequip tests pass.
- **Done:** PR #96. `scene::SpriteLayers` lists layers (name, sheet or image path, order, tint, palette swap) drawn with the entity's `Sprite`: the same frame rectangle, pivot and flip, at its depth, the body in the middle of a stable sub-order (negative orders under it). The engine loads each layer's path once. `rpg::Equipment` has slots with layer orders (back −1, body, legs, head, weapon, offhand); `equip`/`unequip` move items between the inventory and the slots (refusing when nothing can go back), apply modifiers under `equip:<slot>`, show the item's `layer` with its `swap` and grant its `abilities`; `refreshEquipment` re-applies them. Fixture layer sheets (`tests/fixtures/aseprite/make_layers.py`) give the hero armour and a sword; the `equipment_layers` golden shows them in the four directions plus a gold palette-swap variant, matching a CPU composite.

### ✅ M12.6 Hit and hurt boxes
- **Goal:** factions; hitboxes from per-frame `hit:*` slices and hurtboxes, with z-spans; overlap through Box2D queries with the height filter; the `combat` phase; hit events with deduplication per swing (§15.6, §7.3).
- **Depends on:** M12.5.
- **Done when:** tests show a swing hits once per target, misses a target on the ledge above, and ignores friendly factions.
- **Done:** PR #97. `rpg/combat/hitboxes.*`: `FactionDef` records (`factions/`, `allies`, `neutral`) and `FactionTable` (same or allied: friendly, listed: neutral, else hostile). Components `Faction`, `Hurtbox` (the body is the hurtbox) and `Attacker` (box depth, friendly fire, swing state). `hitboxesOf` turns a frame's `hit:*` slices into world boxes: columns across the screen around the foot (half a unit along x and −y per pixel, mirrored with the frame), `depth` units into the screen, rows above the foot as the z-span. `HitboxSystem` (Combat phase) opens and closes swings on the `hitbox:on`/`hitbox:off` frame events (or `beginSwing`/`endSwing`), queries `PhysicsWorld::overlapPolygon` (new) with the z filter and sends `Hit` once per target per swing to hostile hurtboxes. Unit tests cover the box geometry, faction relations, one hit per target per swing, a miss on a ledge target, friendly and neutral targets spared (and hit with friendly fire), an invulnerable hurtbox, and swings driven by frame events.

### ✅ M12.7 Damage pipeline and combat feel
- **Goal:** the data-driven damage pipeline (elements, resistances, crits); knockback impulses, stagger and poise; invulnerability frames; hitstop through local time scale, screen shake, hit flash, damage numbers, death (§15.6).
- **Depends on:** M12.6.
- **Done when:** damage tests reproduce worked examples; a golden at fixed steps shows flash and damage numbers.
- **Done:** PR #98. `rpg/combat/damage.*`: a `DamageRulesDef` record (`combat/rules`) with the formula (default `max(1, attack * power / 100 * (1 - resist) - defence)`, reading only attack, defence, power, resist, level and targetLevel), stat names, crit multiplier and the feel's tuning. `DamageRules::compute` rolls a crit only when the attacker has a chance and rounds half up. `Attacker` gained `power` and `element`, `Hurtbox` gained `iframes`, and the `Poise` component breaks into `Stagger`. `CombatSystem` (Gameplay) turns each `Hit` into damage, `Damaged`, a rising `DamageNumber`, knockback with a hop, i-frames, hitstop on both sides (the new `scene::TimeScale` slows the animator), screen shake (`CameraRig::shake`, whole pixels, deterministic) when the camera's target is hit or on a crit, and a white flash (`Sprite::flash`, drawn as emissive tint); a `Died` marks the entity `Dead`, closes its swing and plays a `death` clip when the sheet has one. The player controller yields to stagger, death, knockback and hitstop; the engine draws damage numbers in the UI. Unit tests reproduce the worked examples (17.5 → 18, crit 26.25 → 26, the minimum 1), the feel in a scene, and shake; the `combat_flash` and `combat_numbers` goldens show the flash and the numbers.

### ✅ M12.8 Abilities and projectiles
- **Goal:** `Ability` records with cost, cooldown, phases from frame events and an effect list; dodge roll; 3D projectiles with arcs, piercing and blob shadows; area effects; ability bindings for the player (§15.6).
- **Depends on:** M12.7.
- **Done when:** tests cover cooldowns, costs and projectile hits across heights; a thrown arc lands on a ledge.
- **Done:** PR #99. `rpg/abilities/abilities.*`: `AbilityDef` records (`abilities/`) with a cost in resource stats (`"mp 10, stamina 5"`), cooldown, clip, startup/active/recovery times and effects (hitbox, projectile, dash, area, status), and `ProjectileDef` records (`projectiles/`) with speed, gravity, arc, launch height, lifetime, radius, pierce, bounce, power, element, on-hit status, explosion radius and blob shadow. `AbilitySystem` (Gameplay) checks and spends costs, runs cooldowns, and moves the phases by time or, when the clip has `ability:active`/`ability:recovery` frame events, by the clip; a stagger or death cancels the ability. While an ability runs the caster's `Attacker` carries its power, element and on-hit status (`Hit` now carries power, element and status too, so projectiles and areas deal their own). The dodge roll is a dash (a constant `Knockback`) with i-frames. Projectiles integrate in 3D: a terrain face stops or bounces them, falling onto a tile top lands them there (`ProjectileLanded`), and hurtboxes are hit when the projectile's sphere meets the body's radius and height span. The player's `Abilities::bindings` ("attack slash, dodge roll") map input actions to abilities. Unit tests cover cost, busy and cooldown, clip-driven phases, the dodge roll, projectile hits across heights, piercing, walls, and a bomb arcing onto a ledge and exploding there.

### ✅ M12.9 HUD, character screens and M12 demo
- **Goal:** stock HUD (bars, ability bar, prompt, damage numbers) and inventory, equipment, stats and abilities screens built with `ui`; `demo_m12` is an arena with training dummies and loot.
- **Depends on:** M12.8.
- **Done when:** a recorded fight replays to identical hashes in CI. **M12 acceptance met.**
- **Done:** PR #100. `app/rpg_hud.*`: `Engine::setHud` turns on the stock HUD, drawn while no screen is open: resource bars (health and mana by default) top-left and the ability bar bottom-right, one box per binding with its key and a shade for the cooldown left; damage numbers (M12.7) and the prompt (M12.3) draw as before. `app/character_screen.*`: `pushCharacterScreen` opens a modal screen with Items (confirm equips equipment and uses consumables), Gear (confirm takes an item off), Stats and Skills tabs, refreshed every update. Projectiles thrown without an aim aim at the ground ahead, so an arc lands on a ledge. The engine now drops its fixed-update hook and start callback before the scene, so game systems they hold can disconnect cleanly. `demo_m12` is an arena on the demo_m3 terrain: three training dummies (by the path, further east, on the plateau), a chest with a sword, gold, potion and bread loot, and the hero's slash, bolt, bomb and roll. `--autopilot` slashes the first dummy down and collects its loot, bolts the second, lobs a bomb onto the plateau's, rolls, opens the chest, equips the sword in the character screen (attack 12 → 20) and logs the acceptance; CI records that fight and replays it, comparing the state and frame hashes. The render test `rpg_hud_test` adds the `rpg_hud` and `rpg_character` goldens. **M12 acceptance met.**

---

## M13 · Enemies and the world

Acceptance (§22): a two-map dungeon with enemies that chase across levels, a boss and a companion; cleared state persists across map changes.

### M13.1 Navigation grid
- **Goal:** per-floor grid from the height grid, shapes and colliders, with per-agent clearance and step-up; links for ramps, stairs, floors and authored jump or drop links; chunk-local rebuilds (§15.7, D21).
- **Depends on:** M12.9.
- **Done when:** tests on fixture maps match expected walkability, including bridges over walkable ground.
- **Done:** PR #103. `rpg/ai/nav_grid.*`: `NavGrid::build(map, colliders, agent)` makes one node per cell and floor with a surface, at the height under the cell's centre. A node is walkable when no wall that blocks the agent (cliffs, the map edge, collider walls) or floor edge with a drop bigger than a step comes within its radius, and no other floor's deck hangs in its head room. Neighbours connect, across floors too, where the surfaces meet within `stepUp` along the whole shared edge (flat ground, ramps and stairs along their slope) and no blocking wall crosses the move; diagonals need both orthogonal detours. `addLink` adds authored jump, drop and ladder links (one way or both, optional cost). `rebuildChunk` recomputes a chunk and the cells around it after an edit, matching a full build. `locate` finds the node under a position; `debugString` draws a floor for tests. Six unit tests cover flat ground and boundary clearance, cliffs, ramps, stairs and corner cutting, a bridge over walkable ground (and a tall agent that cannot pass under it), colliders and kerbs, links, and chunk rebuilds.

### M13.2 Pathfinding and steering
- **Goal:** A* with string-pulling, per-step request budget and path cache; flow fields; path following through Box2D with separation and avoidance; breadcrumb followers (§15.7).
- **Depends on:** M13.1.
- **Done when:** tests find optimal paths across levels; the pathfinding budget in §19 holds in a benchmark test.
- **Done:** PR #104. `rpg/ai/pathfinding.*`: `PathSearch` is a resumable A* with the octile heuristic (moves cost their 3D length, links at least their horizontal span, so paths are optimal); `smoothPath` string-pulls cell paths along straight walks that follow the grid's moves across floors, keeping link ends as waypoints. `PathService` queues requests, spends 1000 node expansions per step (finishing long searches over several steps) and caches found paths by start and goal node. `FlowField` runs Dijkstra from a target over the reversed grid (links included) for hordes. `rpg/ai/steering.*`: `NavMover` drives a Body along its waypoints (jumping to a higher authored-jump waypoint) or a flow field, with separation from other movers and avoidance of bodies ahead, and stops while staggered, dead, stunned or rooted; `Follower` walks its leader's breadcrumb trail and waits at its spacing, and a warp clears the trail. Tests check A* against Dijkstra on random terrain, paths up ramps and over and under a bridge, string-pulling, the service's budget and cache, flow fields, steering in a scene, and a 128×128 benchmark (median step 0.2 ms here; the test checks ≤ 0.5 ms in optimised builds).

### M13.3 Perception and brains
- **Goal:** sight cones with height-aware line of sight, hearing through noise events, memory, alert sharing; `Brain` records as hierarchical state machines with the stock states and Lua custom states; the `ai` phase (§15.7, §7.3).
- **Depends on:** M13.2.
- **Done when:** tests cover losing sight behind a cliff, hearing a footstep, and each stock state transition.
- **Done:** PR #105. `rpg/ai/perception.*`: `PerceptionSystem` (Ai phase) gives each `Perception` the nearest hostile it sees: in range, in the sight cone (or close range), and in a line of sight that terrain, upper-floor decks and collider walls block (`lineOfSight`). It remembers the last known position for `memory` seconds, hears `Noise` events (from `Footsteps`, from hits, and from game code) unless they come from friends, and passes a newly spotted target to allies in `alertRadius`. It sends `Spotted`, `LostSight` and `Alerted`. `rpg/ai/brain.*`: `Brain` records (folder `brains`) choose the calm and combat states and tune them: abilities with weights and ranges, strafe time, flee threshold, leash, wander radius, search time. `BrainSystem` runs the hierarchical state machine. The calm group (idle, wander, patrol, guard) goes to combat on a target and to investigate on a noise. The alert group (chase, attack, strafe, investigate) goes home past the leash and searches when the target is lost. Return goes back to the calm state; flee starts from any state when health is low; dead starts on `Dead`. Brains walk through `PathService` paths and attack through the `AbilitySystem`, or send `BrainAttack` without one. `addState` adds custom states that inherit a group's transitions; Lua scripts add them with `brains.state(name, {group, enter, update, exit})`, and helper functions give scripts the target, the state, movement and arrival. Tests cover lines of sight (cliffs, low walls, decks, colliders), losing sight behind a cliff, the cone, hearing a footstep (and not an ally's), alert sharing, every stock transition, records, and C++ and Lua custom states.

### M13.4 Enemies, spawners and bosses
- **Goal:** `Enemy` and `Encounter` records; Tiled spawners with leash and respawn rules stored in the world state; experience and loot on death; boss phases and the boss bar (§15.7, §13.1).
- **Depends on:** M13.3, M11.3.
- **Done when:** a test kills a "never respawn" enemy, reloads the map, and finds it gone.
- **Done:** PR #106. `rpg/ai/enemies.*`: `Enemy` records (folder `enemies`: prefab, brain, faction, level, base stats, experience, loot, and for bosses a name and health-fraction phases with the brain each switches to) and `Encounter` records (folder `encounters`: weighted enemies, a count range, optional level scaling from the party's level). `EnemySystem::spawn` builds an enemy from its prefab, or as a bare actor: body, faction, hurtbox, perception, mover, brain and full-health stats. `Spawner` objects spawn through the stock `prefabs/Spawner.json` (Spawners are no longer stored-only). Each spawner places its enemies on a ring around itself and homes their brains there, with an optional leash that overrides the brain's (`Brain.leash`). Its respawn rule is `never`, `reentry` or `time`, kept in the world state under `spawner.<map>.<object>.killed` and `.time`. On `Died` an enemy sends `EnemyDefeated` with its experience and last attacker, calls `grantExperience`, drops its loot as pickups, and counts against its spawner. Bosses switch brains as their health passes each phase (`BossPhase`), and `bossBar()` feeds the HUD's new boss bar (`HudDesc::boss`, golden `rpg_boss_bar`). Tests cover records, the never rule across two map reloads, re-entry, timed respawns in play and across loads, experience and loot, and boss phases with the bar.

### M13.5 Map transitions and the world clock
- **Goal:** `Warp` and `Spawn` objects; map changes that persist and apply deltas; map metadata (name, music, ambience, indoor); the world clock driving time of day across maps; fast-travel locations (§15.10).
- **Depends on:** M13.4.
- **Done when:** walking through a warp and back keeps opened chests open and the clock continuous; the §19 transition budget is measured.
- **Done:** PR #107. `sim/scene/map_loader` reads `Warp` objects (areas, a target map relative to the map, a target spawn and a transition: fade, dither, dissolve or none), map metadata (`MapInfo`: displayName, music, ambience, indoor, encounters) and a `location` property on spawns. `Engine::travel` (new `app/engine_travel.cpp`, the first piece split from engine.cpp) loads the map behind the transition, places the players and their followers at the spawn and logs the load time against the §19 budget (`lastTravelMs`; about 1 ms for the fixtures). Warps fire when a player walks in, not on arrival. Maps set the scene's music and ambience, indoor maps stop the weather until the party is outside again, and the world state keeps the hour (`WorldState::hour`, saved in its JSON) so the clock runs on across maps. Spawns with a `location` are discovered within 48 units and listed by `discoveredLocations` for `fastTravel`; Lua's `scene.change` goes through `travel`. Fixed on the way: `scene::setField` (and so `setPersistentField` and the inspector) now copies the whole component, so a Body edit keeps its physics handle instead of crashing the next step. Fixtures `warp_a.tmj` / `warp_b.tmj`; 2 render tests and unit tests for warps, metadata, locations, the hour and the handle.

### M13.6 Party and followers
- **Goal:** party roster, leader switching, followers through warps, ally brains in combat (§15.12).
- **Depends on:** M13.5.
- **Done when:** a companion follows across a warp and fights enemies; leader switching swaps control and camera.
- **Done:** PR #108. `rpg/party/party.*`: `PartyMember` (name, ally brain, spacing) and `Party` (join, leave, setLeader, cycle; `LeaderChanged` and `PartyChanged`). The leader gets the `PlayerController` (tuning carried over) and the camera, and loses any `NavMover`; the others get a `Follower` of the leader, a `NavMover` and their ally `Brain`. Brains gained the calm state `follow`: a follower's home is its leader, so it leashes to the leader and walks back to it after a fight, and its Follower only steers while the brain is in `follow` (`Follower::paused`). Party members are kept across map changes; one that came from a map is taken off it for good (`WorldState::takeFromMap`), so it is not there twice on return. Unit tests cover roles, switching, leaving and a companion that follows, fights an enemy and comes back; a render test takes a map companion through two map changes. Joining from Lua and Ink, and saving the roster, come with M14.

### M13.7 Minimap and M13 demo
- **Goal:** the optional minimap (§15.10); `demo_m13` is a two-map dungeon with patrols across levels, a boss and a companion.
- **Depends on:** M13.6.
- **Done when:** the dungeon can be cleared, and its state persists across leaving and re-entering. **M13 acceptance met.**
- **Done:** PR #109. **M13 acceptance met.**
  - The minimap (`app/minimap.*`, `Engine::setMinimap`, off by default) draws the map's height grid once per map as a small isometric picture (2 × 2 pixels a cell, lighter higher up, cliff edges darker). It sits in the top-right corner of the UI, centred on the player, with markers for the players, party members, nearby enemies (bosses in orange) and warps. New golden `minimap`.
  - `demo_m13` is a two-map crypt (`assets/maps/demo_m13`, built by `make_demo_m13.py` on demo_m4's tiles). A skeleton patrols from the hall up a ramp onto the gallery, two guard the gallery, and the Warden waits in the indoor vault below with a second phase. The hero and Mira (an ally brain) clear it together; Tab switches the leader.
  - `--autopilot` checks the leader switch, clears both floors walking the navigation grid, beats the boss and goes back up and down again to find nothing respawned. It logs "demo_m13: acceptance ok" in about 1,600 steps; CI runs it on Linux and under ASan.
  - Fixed on the way: a spawner that is destroyed (its map unloading) now destroys its living enemies, which used to stay behind in the next map; and the party leader loses its `NavMover`, whose empty path held the leader still.

---

## M14 · Story and saves

Acceptance (§22): the vertical-slice RPG (town, NPC dialogue with choices, a quest, a shop, a dungeon and boss, save and continue) plays start to finish on all three operating systems.

### M14.1 Ink runtime
- **Goal:** pin inkcpp `v0.1.12`; `obskur_cook ink` running `inklecate` `v1.2.1` with committed `.ink.json`; world-state variable binding; external functions; line tags (§15.8, D18).
- **Depends on:** M13.7.
- **Done when:** tests run fixture stories through choices, variable binding both ways, external functions and tags.
- **Done:** PR #117. inkcpp v0.1.12 is fetched and built as `obskur_inkcpp` (runtime and JSON compiler, `third_party/inkcpp`). `rpg/dialogue/ink.*`: `InkStory::fromJson` compiles inklecate's `.ink.json` in memory and lists the story's `VAR`s and `EXTERNAL`s; `InkRunner` plays it: lines with tags, choices with tags, `jump` to knots and stitches, typed `get`/`set` of globals, external functions (`bind`), and `bindWorldState`, which copies world keys into Ink on binding and then mirrors changes both ways (`quest__stage` is the key `quest.stage`). `splitTag`/`tagValue` read `#speaker:mira` style tags. `obskur_cook ink [--inklecate PATH] [--check]` compiles stories with inklecate 1.2.1 into committed JSON, skipping files another story INCLUDEs. Tests run `tests/fixtures/ink/mira.ink` through choices, a purchase through externals, the world binding both ways, jumps and separate runners, and the cook's file selection.

### M14.2 Dialogue screen, NPCs and barks
- **Goal:** dialogue sessions (input lock, camera focus), the stock dialogue screen (portrait, name plate, typewriter with speaker blips, choices), `Npc` records starting knots on interact, bark bubbles (§15.5, §15.8).
- **Depends on:** M14.1.
- **Done when:** goldens of the dialogue screen pass at fixed steps; a test drives an NPC conversation with choices through input.
- **Done:** PR #118. `app/dialogue.*`: the engine's `DialogueDirector` (`Engine::dialogue()`) runs one Ink session at a time on the stock "dialogue" screen along the bottom: portrait (`#portrait:<mood>` picks `<stem>_<mood>.png`), name plate, the line typing out with the record's blip every few characters, then up to six choice buttons. Confirm finishes the typing, then moves on; `#auto` lines move on by themselves; `#speaker` and `#sfx` tags apply. While the screen is open the world sees no player input, and the camera follows the speaker, easing back to the player afterwards. Stock externals: `set_flag`, `flag`, `play_sfx`, and `has_item`, `give_item`, `take_item`, `gold` on the listener's inventory; `bind()` adds more. `rpg/dialogue/npc.*`: `NpcDef` records (folder `npcs`: name, portrait, blip, story, knot, barks) and the `Npc` component; interacting with an NPC starts its knot and sends `Talked`, and every session's end sends `DialogueEnded`. Barks: `Engine::bark()` shows a line in a box over an entity's head; NPCs with barks say the next one when a player comes within range, once per cooldown. `Label` can wrap and reveal part of its text; `UiStack::close` removes a screen from anywhere in the stack. Goldens: `dialogue_typing`, `dialogue_choices`, `dialogue_bark`; a test walks up to an NPC, talks through the choices with the keyboard (buying a potion through `give_item`) and checks the session ends with the camera back on the player.

### M14.3 Quests and journal
- **Goal:** `Quest` records with stages, objectives and rewards; event-driven tracking; the journal screen and tracked-quest HUD line (§15.9).
- **Depends on:** M14.2.
- **Done when:** tests complete a quest by collecting, killing and talking, with Ink reading the quest stage.
- **Done:** PR #119. `rpg/quests/quests.*`: `QuestDef` records (folder `quests`: name, description, ordered stage names, rewards) and `QuestStageDef` records (folder `quest_stages`, id `<quest>.<stage>`: description, objectives, rewards, `next`, `any`). Objectives: `collect`, `defeat` (an enemy or `any`), `talk`, `interact` (a Name or interactable kind), `flag`, `custom`, each with an optional quoted journal line; rewards: items (currencies to the purse), `xp`, `flag`. `QuestTracker` (`Engine::quests()`) listens to `PickedUp`, `EnemyDefeated`, `Talked`, `Interacted` and world-state changes, so nothing polls, and keeps all progress in the world state (`quest.<id>.state`, `.stage`, `.at`, `.o<k>`, `quests.tracked`), so it saves with it and Ink reads `quest__<id>__stage`. It sends `QuestStarted`, `QuestStageChanged`, `QuestObjectiveProgress`, `QuestCompleted` and `QuestFailed`. Ink gets `start_quest`, `advance_quest` and `complete_objective`; Lua gets a `quests` module. The journal screen (`app/journal_screen.*`) lists active, completed and failed quests with the focused one's stage text and objective counts, and confirm tracks a quest; the HUD shows the tracked quest's first open objective under the bars. Goldens `quest_hud` and `quest_journal`; tests complete a quest by collecting, defeating, interacting and talking (driven through input), with Ink lines following the stage.

### M14.4 Cutscenes
- **Goal:** the Lua `cutscene` API (input lock, letterbox, camera moves, actors along nav paths, animations, dialogue, fades, waits) and skipping (§15.12).
- **Depends on:** M14.2.
- **Done when:** a cutscene test reaches the same end state whether played or skipped.
- **Done:** [PR #120](https://github.com/obskure00/ObskurEngine/pull/120). The app’s cutscene director runs Lua sequences on the fixed clock. Scenes can lock input, move the camera, send an actor along a navigation path, play dialogue and fade the screen. Skipping executes the remaining commands and releases control. The director and slice tests compare the actor’s final position, camera and story state after playing and skipping.

### M14.5 Shops and NPC schedules
- **Goal:** `Shop` records with stock, restock and prices; the shop screen with equipment comparison; optional NPC schedules on the world clock (§15.5).
- **Depends on:** M14.3.
- **Done when:** tests cover buying, selling and restock; an NPC walks to its evening location at the scheduled time.
- **Done:** [PR #120](https://github.com/obskure00/ObskurEngine/pull/120). Shop records supply prices and stock to `ShopService` and the shop screen. Transaction tests exercise buying, selling and restocking. NPC schedules use the world clock to route actors between destinations. The sample test advances the hour and checks Oda’s move from the market to the inn.

### M14.6 Save system
- **Goal:** game-state saves with versioning and migrations; slots, autosave on map change, save points; atomic writes; thumbnails; the save and load screens; quicksave via snapshots in development (§15.11, D19).
- **Depends on:** M14.3, M14.4.
- **Done when:** save, load and continue gives the same world-state hash as an uninterrupted run; a v1 fixture save migrates and loads.
- **Done:** [PR #120](https://github.com/obskure00/ObskurEngine/pull/120). Added three manual slots and an autosave, version 2 data, migration from a v1 fixture and atomic file replacement. The slot tests cover a failed write, reloading the previous save and continuing play. The quick checkpoint can restore in-memory state or fall back to a portable save when the world layout changes. It does not rewind Lua coroutines.

### M14.7 Game flow and vertical slice
- **Goal:** the game-flow state machine (title, new game, load, pause, game over, continue, credits); the vertical-slice RPG built as a game project in `games/sample/` from data, Ink and Lua.
- **Depends on:** M14.5, M14.6.
- **Done when:** the slice plays start to finish on all three operating systems, including dying, continuing and loading a save.
- **Done:** [PR #120](https://github.com/obskure00/ObskurEngine/pull/120). The Hollow Bell in `games/sample` connects title, New Game, pause, Game Over, Continue and credits. The route takes a quest in town, crosses into the crypt, dies, resumes from a save, defeats the guardian and reports back. The original Linux run matched 15 recorded hashes. The player replay job covers Linux and macOS development builds. Full Windows gameplay verification remains unconfirmed. M16.5 records the later combat changes.

---

## M15 · RPG tooling

Acceptance (§22): a designer adds a quest with an NPC, dialogue, item reward and warp without C++ or a restart; CI rejects a broken reference.

### M15.1 Tiled RPG integration
- **Goal:** `obskur_cook tiled-project` adds RPG classes (Warp, Spawn, Spawner, Npc, Chest, Pickup, Sign, Door) and enums from record ids and Ink knots; a Tiled extension script that shows warp targets and validation results (§13.1, §17).
- **Depends on:** M14.7.
- **Done when:** the generated project opens in Tiled 1.12 with the enums filled from the sample game.
- **Done:** [PR #120](https://github.com/obskure00/ObskurEngine/pull/120). `obskur_cook tiled-project` exports RPG object classes, record IDs and Ink knots into the sample Tiled project. Tiled 1.12.2 loaded the sample map and generated choices. The extension in `games/sample/extensions` adds **Check warp targets** to the Map menu so designers can inspect a destination before running the game.

### M15.2 World-state, quest and dialogue panels
- **Goal:** the World state, Quests, Dialogue and Saves panels (§17).
- **Depends on:** M14.7.
- **Done when:** jumping a quest to a stage and starting a knot on an NPC work live in the sample game.
- **Done:** [PR #120](https://github.com/obskure00/ObskurEngine/pull/120). The F1 RPG tools expose world values, quest progress, dialogue sessions and save slots. A designer can change a flag, jump to a quest stage or start a named Ink knot in the running game. The sample test exercises these operations against live project data.

### M15.3 Combat and balance panels
- **Goal:** the Combat panel (box overlay, damage log with formula breakdown, brain states, perception cones, nav paths) and the Balance panel (damage calculator, loot simulator, curve plot) (§17).
- **Depends on:** M15.2.
- **Done when:** the damage log breakdown matches the damage tests for the same inputs.
- **Done:** [PR #120](https://github.com/obskure00/ObskurEngine/pull/120). Damage events carry the calculation behind the final hit. The combat tools show damage, brain state and geometry for combat and navigation. The balance tools preview damage, loot rolls and level curves. Damage tests check the breakdown against the result applied by the combat system.

### M15.4 Cheats and console commands
- **Goal:** god mode, give item, set level, warp, click-to-teleport, set time, kill all, exposed as panels and console commands usable from tests (§17).
- **Depends on:** M15.2.
- **Done when:** a test script drives the sample game to its boss through console commands.
- **Done:** [PR #120](https://github.com/obskure00/ObskurEngine/pull/120). Added playtest commands in `engine/src/app/rpg_tools.cpp`, including `/god`, `/give`, `/level`, `/warp`, `/teleport`, `/time` and `/killall`. The sample test changes the hour and player state, teleports, restores a checkpoint, travels to the crypt and clears enemies through the live command path.

### M15.5 Content validation in CI
- **Goal:** `obskur_cook validate` extended to maps, warps, spawners, Ink knots and external functions, string keys and assets; a reachability report for quests and maps (§16.3).
- **Depends on:** M15.1.
- **Done when:** engine CI validates the sample game and the template; fixtures with each kind of broken reference fail with a clear message.
- **Done:** [PR #120](https://github.com/obskure00/ObskurEngine/pull/120). CI runs `obskur_cook validate` on the sample and generated template and checks that the Tiled project is current. Tests break warp destinations, spawn names, enemy IDs, Ink knots and external functions, quest objectives and reward items in a scratch copy. They check that diagnostics identify the broken reference at its source.

### M15.6 Playtest capture and M15 check
- **Goal:** the player records input and periodic world-state hashes in development builds; a bug-report bundle (save, replay, log, screenshot) from one key; replay in the editor.
- **Depends on:** M15.4, M15.5.
- **Done when:** a recorded playtest of the slice replays to identical hashes, and the designer-walkthrough acceptance (new quest end to end without C++ or a restart) is shown in a guide draft. **M15 acceptance met.**
- **Done:** [PR #120](https://github.com/obskure00/ObskurEngine/pull/120). F8 bundles a save, input replay, log and screenshot under `playtest/`. The original 880-step capture and a fresh report replayed to matching hashes. The [designer walkthrough](DESIGNER_WALKTHROUGH.md#add-a-quest-while-the-game-is-running) and its regression test add a courier, Ink conversation, quest, warp and item reward to a running project and verify the reward on the same player instance.

---

## Production roadmap

M16 moved the Hollow Bell fight into the stock player. M17 established two art profiles for the same encounter. M18 builds on those scenes to test materials and lighting. Each **Done** entry below links to the change and describes the evidence and limits. Add one with each subsequent step, keeping its original acceptance criteria visible.

### Assessment at M15

| Evidence in the repository | What it tells us | First decision |
|---|---|---|
| [M13 demo](../apps/demos/demo_m13/main.cpp), [stock player](../engine/src/app/game_project.cpp) and [sample enemy](../games/sample/scripts/enemy.lua) | The demo assembles combat and AI in C++. The sample counts hits in Lua. Passing the sample replay alone cannot demonstrate that a new project can combine these systems. | Put system ownership and lifecycle in the stock player first. |
| [Dusk courtyard](images/dusk_courtyard.png) and [Tiled layer support](../engine/src/sim/world/tiled_map.hpp) | Projection, terrain, foliage and lighting already cover much of the classic reference. The remaining visual gap includes authored silhouettes, surface detail, animation and composition. | Produce one finished corner at each art scale before expanding the asset library. |
| [Texture atlas](../engine/src/render/atlas.hpp), [animation import](../engine/src/sim/anim/sprite_sheet.hpp) and [HUD](../engine/src/app/rpg_hud.hpp) | Higher resolution increases fill cost, sprite memory and authoring effort. An ornate HUD also needs its own layout and scaling. | Measure a representative scene and test readable controls at both scales. |
| [Live designer walkthrough](DESIGNER_WALKTHROUGH.md) and [save implementation](../engine/src/app/save_game.cpp) | A small quest can be edited live. A campaign adds external edits, asset lifetimes, save upgrades and recovery after failure. | Prove edit, undo, travel and recovery with persistent IDs before committing to a large world. |

### Two visual targets, one game

| Target | Working specification | Review evidence |
|---|---|---|
| Classic | 240×135 internal, 8× integer enlargement at 1080p. Prioritise clean clusters, muted hue shifts, readable silhouettes and local pools of light. | Dusk still, slow pan, rider behind a fence, player at the doorway. |
| Detailed | 640×360 comparison build using the existing §19 GPU budget. | Same camera path, frame timings and a legibility review. Use as a possible fallback. |
| Painterly | Trial at 1280×720 with separately authored assets, layered foliage, warm and cool light contrast and a framed HUD. The reference’s internal resolution is unknown. | Repeat the same encounters at matched framing. Inspect moving shadows, enemy tells, picking, interface text and memory. |

At 1280×720 a full-screen pass touches about 28.4 times as many pixels as at 240×135. This ratio describes pixel count only. Before approving the painterly preset, name the target GPU, driver, display and release build, set a frame and memory budget, and capture the same route after warm-up. Keep the §19 baseline intact. A 60 Hz target allows 16.67 ms for the whole frame. If the route misses its budget, compare lower-cost shadows and fog against a lower internal resolution before committing the art team.

Use separate evidence for correctness and art direction. CI checks replay outcomes, frame alignment and deterministic fixtures. Artists review native-size stills and motion at the intended display scale. Every art review should identify a visible problem, its location and the change requested. Keep the approved baseline and record why it changed.

### Delivery sequence

| Milestone | Work | Acceptance test |
|---|---|---|
| [M16](#m16) | Integrated RPG runtime | An encounter authored in records and scripts runs in the stock player, survives travel and reload, and completes a quest through combat events. |
| [M17](#m17) | Art direction and scalable rendering | One courtyard can switch between two authored art sets while collisions, interactions and recorded gameplay remain equivalent. |
| [M18](#m18) | Materials and lighting | The tree and torch illuminate different surfaces convincingly at dusk while the classic preset retains its palette and sharp silhouettes. |
| [M19](#m19) | Integrated world editing | A designer builds a playable room in the editor, reopens it in Tiled and returns without losing authored properties or persistent IDs. |
| [M20](#m20) | Terrain, foliage and architecture | A designer paints a courtyard, walks under an arch and enters a roofed room with correct visibility, collision and navigation. |
| [M21](#m21) | Animation and modular characters | An equipped hero runs, turns, attacks and rides in eight directions with consistent feet, attachment order and hit timing. |
| [M22](#m22) | Combat feel and effects | A player can learn and defeat a two-phase enemy from visible and audible cues with optional feedback disabled. |
| [M23](#m23) | HUD and interface production | The full game loop works with keyboard, mouse or controller at both art scales and in both sample languages. |
| [M24](#m24) | Visual RPG authoring | A designer authors a branching encounter and its rewards, previews both outcomes and fixes a broken reference without C++ or a restart. |
| [M25](#m25) | Large worlds and persistent state | Repeated travel through a connected region preserves world changes and returns memory to a documented steady range. |
| [M26](#m26) | Optional RPG modules | Two projects use different module combinations. Disabling a module leaves the core sample playable and validation explains every missing dependency. |
| [M27](#m27) | The Silent Chapel reference game | An independent creator changes an encounter using the public tools, then plays the finished game from title to credits in both visual styles. |
| [M28](#m28) | Hardening, profiling, packaging and documentation | Meet §19 on reference hardware, verify the approved higher-resolution budgets and ship tested desktop packages and reproducible guides from a clean checkout. |

### When to start building your game

| Checkpoint | Work to start | Evidence to require before scaling up |
|---|---|---|
| After M16 | Prototype a quest, an enemy and a reward in the stock player. | A designer can change the fight through project files and recover the same quest state after loading. |
| After M18 | Choose an art direction and commission the first environment kit. | Review both art versions in motion on target hardware. Record the artist hours and memory per finished prop, actor and terrain set. |
| After M20 | Build one complete area with an exterior, an interior and a return path. | A second designer can reuse the kit and edit the area without breaking existing saves. |
| After M24 | Produce quests and encounters in parallel with tool fixes. | A designer can ship a self-contained content change through validation without an engine rebuild. |
| After M25 | Expand to campaign scale. | The travel and recovery tests pass for the intended world size. Select only the M26 modules the game uses. |
| After M27 | Freeze release content and begin M28. | The reference game works through public tools, both visual reviews are signed off and the remaining work has a named release check. |

### What to protect during development

- **At each step** keep tests, a short working example and any schema or migration notes beside the change. Track frame time and memory whenever a step touches rendering, assets or simulation. Fix regressions while their cause is local.
- **Before M19** review D9 and §17. Tiled remains the interchange format and external editor. Adding an in-engine writer requires a decision record, round-trip tests and an explicit policy for unsupported data.
- **Before M25 and M26** confirm which features the reference game actually needs. Streaming, crafting and mounts have separate costs. Record a decision to implement or defer each optional item and adjust its acceptance route before starting that step. Keep optional systems disabled by default.
- **At M28** run formal profiling, harden the complete game, build distributable packages and publish the documentation against the stable public API. The final pass uses the actual game content, including the worst scenes and longest save histories.
- **Outside this proposal** keep the other §24 extensions separate, including turn-based combat, multiplayer, procedural dungeons and a replacement graphics backend. New materials, editors and streaming are proposals subject to the decision process in §25.

---

<a id="m16"></a>

## M16 · Integrated RPG runtime

**Acceptance** · An encounter authored in records and scripts runs in the stock player, survives travel and reload, and completes a quest through combat events.

### M16.1 Runtime ownership
- **Goal** · Compare the setup in `apps/demos/demo_m13/main.cpp` with `engine/src/app/game_project.cpp` and `game_flow.cpp`. Document which services own records, listeners, systems and map resources. Add an opt-in manifest section with defaults for old projects.
- **Depends on** · M15.6.
- **Done when** · Minimal, native and Hollow Bell projects start unchanged. An incompatible configuration names the missing dependency before play.
- **Done:** [PR #122](https://github.com/obskure00/ObskurEngine/pull/122). The stock player now owns optional stat and status updates through the project manifest. The cook tool and player share dependency checks, and startup rejects duplicate native callbacks before loading the map. Minimal, Native and Hollow Bell still start with their earlier manifests. The [ownership guide](PROJECT_RUNTIME.md) separates project services from map resources.

### M16.2 Combat and ability setup
- **Goal** · Have the project runtime install stats, status effects, factions, abilities, hitboxes and damage in a defined order. Bind action slots to records and animation events.
- **Depends on** · M16.1.
- **Done when** · A sword and a ranged ability consume resources, hit only eligible targets and emit one damage event each. The HUD and damage log agree.
- **Done:** [PR #123](https://github.com/obskure00/ObskurEngine/pull/123). The runtime installs combat listeners once per scene and connects authored abilities, costs, factions and action slots to animation events and the HUD. Repeated one-shot attacks restart their clips. A missing recovery event falls back to timed phases. The sword and ranged tests check MP, one damage event per hit, rejected repeats and friendly, neutral and distant targets. See [combat setup](PROJECT_RUNTIME.md#combat-and-action-slots).

### M16.3 Enemies and companions
- **Goal** · Install navigation, perception, brains, encounters and party following. Rebuild map-bound data on travel. Share the same rules with native projects.
- **Depends on** · M16.2.
- **Done when** · A companion follows through a warp, a guard loses sight behind a wall and a boss changes phase once. Returning does not duplicate actors or listeners.
- **Done:** [PR #124](https://github.com/obskure00/ObskurEngine/pull/124). `systems.actors` connects navigation, perception, brains, encounters, boss phases and party following. Native projects use `Engine::projectActors`. A two-map test follows the same companion through two round trips, checks a guard losing sight behind a wall and verifies that the boss changes phase once and uses its new attack. Navigation and visibility rebuild for each map. See [actor setup](PROJECT_RUNTIME.md#enemies-and-companions).

### M16.4 Save and reload boundaries
- **Goal** · List persistent and transient state for every installed system. Reconnect stable IDs after load and rebuild paths. Define what happens when active records change or disappear.
- **Depends on** · M16.3.
- **Done when** · Tests cover a defeated boss, a cooldown, an equipped item, a missing record and a failed reload. A failed edit leaves the previous playable data intact.
- **Done:** [PR #125](https://github.com/obskure00/ObskurEngine/pull/125). Stable keys reconnect the party after loading. Cleared encounters, equipment and cooldowns persist while paths and listeners rebuild. Staged edits validate live references before replacing data. Tests cover shuffled party order, repeated restores, an attack in progress, duplicate keys and recovery from a rejected edit. Experimental actor saves predating stable keys require a fresh start. See [save compatibility](PROJECT_RUNTIME.md#save-and-reload-boundaries).

### M16.5 Replace the scripted combat shortcut
- **Goal** · Port the hit counters in `games/sample/scripts/enemy.lua` to authored combat and encounter records. Keep Lua for story reactions. Preserve the old replay against its original fixture or document a versioned replacement.
- **Depends on** · M16.4.
- **Done when** · Run the town-to-credits route with death and Continue, then a second route using a different ability. Quest progress, rewards and combat logs agree. Explain every changed replay checkpoint.
- **Done:** [PR #126](https://github.com/obskure00/ObskurEngine/pull/126). The Hollow Bell 2.0 uses encounter records, Strike, Cleave, Bite and Fury in place of Lua hit counters. Lua still handles the seal and reveal. Guardian defeat advances the quest. Strike (880 steps) and Cleave (892 steps) each matched 15 hashes through death, Continue, the half-health phase and credits, with three attributed kills and one bell. The [replay notes](DESIGNER_WALKTHROUGH.md#replay-changes-in-version-20) explain the checkpoints and preserve the original fixture at `e483772`.

---

<a id="m17"></a>

## M17 · Art direction and scalable rendering

**Acceptance** · One courtyard can switch between two authored art sets while collisions, interactions and recorded gameplay remain equivalent.

### M17.1 Art specification and test scene
- **Goal** · Start an original chapel courtyard project with a rider, fence, raised path, lit doorway and tree. Specify tile dimensions, pivots, light direction, palette ramps, material channels and silhouettes. Draw a small finished section for each target before producing a full tileset.
- **Depends on** · M16.5.
- **Done when** · An artist can import a new prop and line up its foot, shadow and occlusion on both sides of the fence. Store source, export settings and approved crops.
- **Done:** [PR #127](https://github.com/obskure00/ObskurEngine/pull/127). Added [Cinder Orchard](../art/courtyard/README.md), a runnable garden with a mounted rider, raised path, solid rail, tree and illuminated chapel. The editable source records palette ramps, pivots, materials and export settings. A scratch import replaced the lantern with an urn on both sides of the fence. Render tests check contact, depth and lighting. The project owner approved both pairs of review plates. Classic used engine frames and the dusk study used offline lighting.

### M17.2 Separate art scale from viewport size
- **Goal** · Keep the 2:1 projection and logical world units. Define art pixels per world unit, camera framing, world-to-screen conversion and inverse picking. Retain the current one-to-one default.
- **Depends on** · M17.1.
- **Done when** · At 240×135, 640×360 and the proposed 1280×720 target, the same landmarks and player occupy the intended portion of the frame. Picking works after resize and letterboxing.
- **Done:** [PR #128](https://github.com/obskure00/ObskurEngine/pull/128). `worldViewWidth` and `artPixelsPerUnit` separate world art density from UI resolution. Classic and Dense use the same world coordinates. Tests cover resize, camera margins, inverse picking and terrain edits at 240×135, 640×360 and 1280×720. All six 120-step runs ended at `f219533e62839836`. Dense uses four times the art pixels per axis and sixteen times the world pixels.

### M17.3 Atlas and import limits
- **Goal** · Measure the current 2048² atlas with eight-direction animation, equipment and matching material sheets. Report per-page usage, padding and rejected frames. Split oversized sheets at frame boundaries when needed.
- **Depends on** · M17.2.
- **Done when** · A deliberately oversized sheet imports without bleeding or channel mismatch, or reports the oversized frame and supported limits. Reloading it repeatedly stabilises memory use.
- **Done:** [PR #129](https://github.com/obskure00/ObskurEngine/pull/129). Oversized Aseprite sheets split into padded frame regions shared by drawing, picking, equipment, shadows and material channels. The Render panel reports page usage, padding and rejected frames. The 128-frame study occupied 100 and 28 slots on two 2048² pages. Reload tests check borders, channel removal and preservation of live slots after errors. See [atlas limits](ATLAS_LIMITS.md) for individual frame and plain PNG restrictions.

### M17.4 Quality settings
- **Goal** · Separate shadow, bloom and fog costs from sprite resolution. Add fallbacks for constrained hardware, preserve sharp sampling and expose the cost of each pass.
- **Depends on** · M17.3.
- **Done when** · Capture identical camera paths at all three resolutions. Record median and 95th-percentile GPU time on named hardware. Track peak engine-requested texture storage during startup and the sweep, report live allocations by subsystem and enforce regression limits in render tests. Select supported presets using the evidence.
- **Done:** [PR #130](https://github.com/obskure00/ObskurEngine/pull/130). Added Full, Balanced and Low presets, independent feature switches and the `obskur_quality` camera sweep. The [quality report](QUALITY.md) records nine RTX 5080 runs with matching camera paths and final simulation hashes. F1 and regression tests track requested texture bytes by group. The 48 MiB regression ceiling covers requested storage through startup for the Full 1280×720 dusk fixture. Physical VRAM residency remains a separate hardware measurement.

### M17.5 Visual review and regression scenes
- **Goal** · Keep a daylight frame, a dusk frame and a slow camera pan for each art direction. Add deterministic image tests for pixel alignment and layer order, with artist review for composition.
- **Depends on** · M17.4.
- **Done when** · The hero, gate and enemy remain distinguishable in motion. Replaying the same input produces the same objective and combat outcomes across profiles. Record the chosen target and any remaining budget gap.
- **Done:** [PR #131](https://github.com/obskure00/ObskurEngine/pull/131). The [Bell Warden review](../art/courtyard/README.md#bell-warden-review) pairs four stills with two 49-frame pans. Tests check camera snapping, rider, enemy and gate picking, depth order and identical quest and combat outcomes across profiles. Two injected hits take the warden from 30 HP to 15 and then zero. The test begins at the combat event boundary. The project owner approved both compositions at `fd9e6d5`.

---

<a id="m18"></a>

## M18 · Materials and lighting

**Acceptance** · The tree and torch illuminate different surfaces convincingly at dusk while the classic preset retains its palette and sharp silhouettes.

### M18.1 Material preview
- **Goal** · Extend the Aseprite channel workflow for albedo, normal, emissive and depth. Prototype occlusion, roughness and specular masks on stone, cloth and metal. Provide neutral defaults and a rotating preview light.
- **Depends on** · M17.5.
- **Done when** · Old sheets retain their appearance. Invalid dimensions identify the channel and frame. Artists can distinguish polished metal from wet stone under the same light.
- **Done:** [PR #132](https://github.com/obskure00/ObskurEngine/pull/132). `obskur_cook material` produces an [interactive turntable](../art/materials/README.md) with 16 light angles and individual channel views. Slate, cloth and bronze demonstrate optional occlusion, roughness and specular masks with neutral defaults. These masks remain offline previews. Automated checks exercised the exporter with a stand-in. A live Aseprite session was unavailable.

### M18.2 Contact and cast shadows
- **Goal** · Compare painted occlusion, contact shadows and softer heightfield sampling at the chapel steps. Keep the existing crisp mode. Test fence posts and moving characters at several heights.
- **Depends on** · M18.1.
- **Done when** · A walk past the stairs shows contact at the feet, no shadow through a floor and no shimmering across a slow pan. Publish the cost difference.
- **Done:** [PR #133](https://github.com/obskure00/ObskurEngine/pull/133). Added optional smooth ground contacts and five world-anchored sun rays through `--quality soft`. Render tests cover shadow edges and camera motion. The [software comparison](QUALITY.md) measured a median shadow pass of 249.372 ms against 54.717 ms for Full. The extra sampling stays opt-in. The measurements describe Mesa llvmpipe only.

### M18.3 Local illumination
- **Goal** · Combine emissive branches with bounded light emitters. Test a broad canopy light and a window pattern, with wall blocking and falloff controls. Evaluate baked static fill only if the existing light budget is insufficient.
- **Depends on** · M18.2.
- **Done when** · Switch each source off independently. The trunk, ground and nearby rider respond, the wall shields the interior and two adjacent lights fade smoothly.
- **Done:** [PR #134](https://github.com/obskure00/ObskurEngine/pull/134). Added bounded light falloff and shadow settings for sprite emitters, plus the EmberTree and WindowPool prefabs in both gardens. Render tests isolate canopy, torch and window contributions, check a wall shielding the rider and verify smooth overlap between local lights. The courtyard review now mounts quest data before asynchronous project reads. All ten started CI jobs passed. The unassigned macOS development job expired without running any steps.

### M18.4 Atmosphere and colour
- **Goal** · Tune multiscale glow, fog, grading, shafts and exposure together. Give effects independent intensity caps and previews. Keep combat tells visible against emissive surfaces.
- **Depends on** · M18.3.
- **Done when** · At dusk and night the flame core retains detail, fog separates the distant cliffs and the attack warning remains readable with bloom off or on.
- **Done:** [PR #135](https://github.com/obskure00/ObskurEngine/pull/135). The [atmosphere controls](QUALITY.md#preview-atmosphere-and-colour) expose bloom spread, halo and shaft limits, fog opacity after dithering, exposure and LUT strength. Tests check zone blending, invalid values and independent previews. At dusk and night, with bloom on and off, a three-tone flame retained detail and fog separated the cliff from the plateau. The smallest measured brightness difference between warning and outline was 105 on a 255-point scale, above the fixture’s threshold of 85.

### M18.5 Lighting presets
- **Goal** · Save reusable indoor, daylight and dusk presets with per-zone overrides. Include before-and-after cards and debug views for material, depth and lighting contributions.
- **Depends on** · M18.4.
- **Done when** · An artist relights the test scene without editing a shader. Compare the approved frames and pass costs against M17. Keep additional shading techniques only when the comparison justifies them.
- **Done:** [PR #136](https://github.com/obskure00/ObskurEngine/pull/136). The F1 picker loads daylight, indoor and dusk presets. A porch override changes local exposure and fog without replacing the base environment. The [comparison cards and pass measurements](../art/courtyard/README.md#lighting-comparison) include material, depth and lighting views. Daylight matches the M17 reference frames exactly. The project owner tried the relighting workflow at `ed8a681` and approved both styles. The software timing comparison does not establish a hardware speedup.

---

<a id="m19"></a>

## M19 · Integrated world editing

**Acceptance** · A designer builds a playable room in the editor, reopens it in Tiled and returns without losing authored properties or persistent IDs.

### M19.1 Map document contract
- **Goal** · Review D9 and §17 before adding a second map writer. Specify the editable Tiled subset, relative paths, unknown fields, stable IDs and external-change detection. Keep unsupported maps read-only until safe.
- **Depends on** · M18.5.
- **Done when** · Round-trip fixtures preserve custom properties, layers, external tileset references and object IDs. An unsupported feature cannot be silently discarded.
- **Done:** [PR #138](https://github.com/obskure00/ObskurEngine/pull/138). The [map document contract](ARCHITECTURE.md#171-map-document-contract) separates Tiled authoring data from runtime import. Five maps round-trip with their metadata, layers, external references and IDs intact. Tests reject ambiguous IDs, unsupported structures and unsafe paths, and detect changed or missing source bytes. The feature fixture now derives its next object ID from the largest existing ID. Serialization is in memory only.

### M19.2 Transactions and recovery
- **Goal** · Implement undoable create, delete, transform, duplicate, group and property commands. Add multi-selection, dirty indicators, atomic saves, recovery and conflict handling.
- **Depends on** · M19.1.
- **Done when** · Undo and redo a mixed sequence to matching document states. Simulate an interrupted write and a simultaneous Tiled edit without overwriting either version.
- **Done:** [PR #139](https://github.com/obskure00/ObskurEngine/pull/139). [Map sessions](ARCHITECTURE.md#172-transactions-and-recovery) track selected IDs, dirty state and undo history for create, delete, transform, duplicate, group and property edits. Tests undo and redo a mixed sequence, recover a staged save after reopening, and preserve the original, local edits and a conflicting Tiled version. The headless session supplies state and commands for the M19.3 workspace.

### M19.3 World workspace
- **Goal** · Add hierarchy, asset browser, drag-and-drop prefabs, grid and free snapping, floor isolation, marquee selection and linked prefab overrides to the existing ImGui editor.
- **Depends on** · M19.2.
- **Done when** · Place a gate, lamp and actor from the browser. Edit the prefab base and verify local overrides survive reopening. Picks select the visible object at both art scales.
- **Done:** [PR #140](https://github.com/obskure00/ObskurEngine/pull/140). The F1 [World workspace](ARCHITECTURE.md#173-world-workspace) adds a floor-filtered hierarchy, prefab browser, grid or free drops, marquee selection and linked numeric and boolean overrides. Tests drag a prefab through ImGui, reopen Chapel, DoorGlow and Warden placements after a base edit, and pick visible sprites in Classic and Dense. Stacked floors use isolated pins. Saved changes appear in the runtime scene on reload.

### M19.4 Geometry and gameplay tools
- **Goal** · Paint ground, elevation, ramps and cliffs. Edit collision spans, zones, lights, spawn points, warp destinations and navigation blockers with in-place previews.
- **Depends on** · M19.3.
- **Done when** · Draw a raised room with stairs, a blocked edge and a return warp. The navigation preview and an actor following the route agree.
- **Done:** [PR #141](https://github.com/obskure00/ObskurEngine/pull/141). [Geometry mode](ARCHITECTURE.md#174-geometry-and-navigation) adds undoable terrain, slope, cliff, collision, edge, zone, light, spawn and warp stamps. The top-down plan previews static navigation for the default agent. Tests rebuild a raised room from exported bytes, steer a physics actor up its stairs around a blocked edge into a return warp, and verify that undo restores the direct route in ImGui. The sample town includes matching slope art and height tiles.

### M19.5 Play and stop
- **Goal** · Launch an isolated preview from the cursor or a spawn. Separate unsaved source edits, runtime changes and player preferences. Make applying a preview change explicit and undoable.
- **Depends on** · M19.4.
- **Done when** · Open a chest and defeat a guard in preview. Stop restores the original map and save state. Apply only a lamp edit and reopen the same map in Tiled.
- **Done:** [PR #142](https://github.com/obskure00/ObskurEngine/pull/142). [Play and stop](ARCHITECTURE.md#175-play-and-stop) launches the stock player on a temporary copy of the unsaved map at a spawn or cursor with private preferences and saves. Tests open a chest, defeat the guardian, stop without changing the source, then apply and undo a single lamp intensity. Tiled 1.12.2 re-exported the applied lamp with its ID, radius and intensity intact. Previews support loose data projects without native modules or symlinks.

---

<a id="m20"></a>

## M20 · Terrain, foliage and architecture

**Acceptance** · A designer paints a courtyard, walks under an arch and enters a roofed room with correct visibility, collision and navigation.

### M20.1 Transitions and variations
- **Goal** · Add terrain edge and corner rules, weighted alternatives and manual overrides for grass, worn paths, stone and moss. Derive variation from stable cell coordinates and a project seed.
- **Depends on** · M19.5.
- **Done when** · Repainting a single cell changes only the relevant neighbourhood. Adjacent chunks meet without seams and hand-painted tiles survive regeneration.
- **Done:** [PR #143](https://github.com/obskure00/ObskurEngine/pull/143). [Terrain rules](ARCHITECTURE.md#103-terrain-painting-and-autotiling) select weighted tops and edge and corner variants by project seed, cell and floor. The [meadow](../tests/fixtures/meadow) covers grass, worn path, stone and moss. Tests exercise 768 neighbourhoods, compare a four-chunk [repaint](../tests/render/goldens/meadow_repaint.png) to a full rebuild and preserve the manual Ground stone through undo and reopen. Tiled 1.12.2 retained both layers on re-export. Blends connect full cells at equal elevation and choose one target terrain per cell.

### M20.2 Detail brushes
- **Goal** · Build on GroundCover and Decor with clustered foliage, density and exclusion masks, surface decals and saved biome brushes. Keep decorative randomness separate from simulation RNG.
- **Depends on** · M20.1.
- **Done when** · Paint a meadow and clear a footpath. Save and reopen to matching placements. Decorating a map leaves the combat replay unchanged.
- **Done:** [PR #144](https://github.com/obskure00/ObskurEngine/pull/144). [Detail brushes](ARCHITECTURE.md#detail-brushes) save named foliage settings per map and floor. Density tiles, seeded clusters, visual decals and reversible exclusions produce the [decorated meadow](../tests/render/goldens/meadow_details.png). Tests compare placements after undo and reopen, then replay three attacks and compare health and simulation hashes on all 36 steps. Tiled 1.12.2 retained all five layers and brush properties after renumbering tile IDs. Masks exclude placement cells, so neighbouring sprites can overhang a path.

### M20.3 Modular structures
- **Goal** · Author reusable wall runs, corners, arches, windows, ivy and roof groups with linked collision, depth and attachment metadata. Preview segment joins from both diagonals.
- **Depends on** · M20.2.
- **Done when** · Build two different chapel entrances from one kit. A rider passes behind each wall and through each opening without popping or snagging.
- **Done:** [PR #145](https://github.com/obskure00/ObskurEngine/pull/145). The [Structure brush](ARCHITECTURE.md#modular-structures) previews both diagonals and stamps linked walls, corners, open arches, windows, ivy and roof strips as one undoable group. The [Bell gate](../tests/render/goldens/chapel_bell.png) and [Vine court](../tests/render/goldens/chapel_vine.png) use one kit. Tests check segment collision, routing, rider movement and visibility at each step. Tiled 1.12.2 preserved all 29 placed objects and typed links. Stamps require level ground. Roof pieces are eaves and arches have no overhead collision.

### M20.4 Interiors and overlapping floors
- **Goal** · Add roof and wall visibility groups, configurable cutaways, floor-aware interaction and bridge clearance. Share the selected floor between picking and navigation.
- **Depends on** · M20.3.
- **Done when** · Walk above and below a bridge, then enter and exit the chapel. Only the intended floor receives clicks. Hidden roofs return after leaving.
- **Done:** [PR #146](https://github.com/obskure00/ObskurEngine/pull/146). The [Cutaway brush](ARCHITECTURE.md#interiors-and-overlapping-floors) links rooms to roof and wall groups. The [chapel fixture](../tests/fixtures/chapel/interior.tmj) exercises nested thresholds, restoration and solid hidden walls. Tiled 1.12.2 retained the 14 objects and typed links. Sprite and navigation picks share a floor index. Tests cover overlapping hits, player interaction, clearance and jumping beneath a deck. Cutaways track the followed actor and affect sprite rendering and picking only.

### M20.5 Environment review
- **Goal** · Dress the courtyard with a river edge, waterfall, lanterns and foreground canopy. Coordinate wind, reflections and reveal masks. Document the brush settings and editable source files.
- **Depends on** · M20.4.
- **Done when** · Review the same route at noon and dusk with effects disabled and enabled. A second designer can extend the path without hand-fixing every border.
- **Done:** [PR #147](https://github.com/obskure00/ObskurEngine/pull/147). [Millrace](../art/courtyard/README.md#millrace-review) adds a playable Classic riverbank, six-frame waterfall, lanterns, wind and a canopy that reveals the rider. Four comparison strips replay one route at noon and dusk with effects off and on. Editor tests extend the path with one stamp and verify automatic edges and corners after reopening, undo and redo. The [ride around the chapel](../art/courtyard/README.md#ride-around-the-chapel) uses eight directional poses, solid trunks, a closed chapel with two depth planes and a light-blocking foundation. Tests check steering, idle facing and collision on all four sides. The poses have no stride cycle. The project owner verified the automatic path extension and steering and collision fixes on Windows. Follow-up tests keep walls and trees opaque in front and check that both chapel faces reveal together from behind.

---

<a id="m21"></a>

## M21 · Animation and modular characters

**Acceptance** · An equipped hero runs, turns, attacks and rides in eight directions with consistent feet, attachment order and hit timing.

### M21.1 Animation graph
- **Goal** · Add reusable states, explicit transitions, priority, interruption windows and a timeline preview over the existing tagged clips. Define looping, missing-direction and fallback behaviour.
- **Depends on** · M20.5.
- **Done when** · Automated traces cover idle, movement, attack, hurt and death. Interrupting an attack never repeats or drops an already committed event.
- **Done:** [PR #148](https://github.com/obskure00/ObskurEngine/pull/148). [Animation graphs](ARCHITECTURE.md#animation-graphs-and-timeline) share validated states and use explicit signals, priority and fixed-step interruption windows. The Inspector previews tagged frames and events. Tests interrupt every attack tick, check competing signals, turns, missing directions, hitstop and incompatible reloads, and verify that an interrupted swing cannot hit from its next state. Graphs are native runtime components. The traces reuse the hero sheet with synthetic hurt and death tags.

### M21.2 Motion and events
- **Goal** · Place footfalls, swing windows, sound cues, movement and casting markers on fixed ticks. Define how authored movement meets collision and input buffering.
- **Depends on** · M21.1.
- **Done when** · The same recording at different render rates produces identical displacement, damage ticks and resource usage. A wall stops a lunge.
- **Done:** [PR #149](https://github.com/obskure00/ObskurEngine/pull/149). [Fixed-tick tracks](ARCHITECTURE.md#motion-and-events-on-fixed-ticks) add footfall and sound cues, swing windows, travel and casts to graph states. Early input expires on advancing steps. Box2D resolves committed movement and discards blocked distance. The Inspector lists markers. One recorded lunge gives identical positions, damage ticks and resource use at simulated 30, 60 and 144 Hz with and without a wall. Tests cover insufficient mana, interruption windows, holds and invalid tracks. Sound cues need game-specific audio bindings.

### M21.3 Character composition
- **Goal** · Build an equipment preview for body, hair, armour, cloak, hand items and palette variants. Reuse attachment slices with per-facing layer order and consistent depth.
- **Depends on** · M21.2.
- **Done when** · Swap a sword and shield while turning. A missing attachment produces a useful warning. The paper doll, equipped stats and saved appearance agree.
- **Done:** [PR #150](https://github.com/obskure00/ObskurEngine/pull/150). The [Inspector outfit preview](ARCHITECTURE.md#character-composition) shows body, hair, cloak, armour, both hands and palette variants. Grip slices align mirrored parts and change draw order by facing on the actor’s depth plane. Invalid grips warn and skip just that part. Character screen equips, playtest checkpoints and portable saves keep gear, bonuses and appearance together. Tests compare all 24 combinations in the [turn sheet](../tests/render/goldens/outfit.png) with OpenGL, including diagonal fallback, and check failed loads. The preview is unlit. Saves rebuild item layers from records.

### M21.4 Rider and mount
- **Goal** · Author a saddle attachment, synchronized stride markers, shared depth and mount and dismount clips. Keep independent steering and ownership for M26.
- **Depends on** · M21.3.
- **Done when** · A rider crosses the fence and passes under the arch without splitting the layers. A blocked dismount returns to the mounted pose.
- **Done:** [PR #151](https://github.com/obskure00/ObskurEngine/pull/151). [Millrace](../art/courtyard/README.md#ride-around-the-chapel) splits the rider and mare across two synchronized sheets. Saddle slices, stride markers, mirrored mounts and dismounts share a frame clock and depth plane. Interact steps down or remounts while stopped. A blocked landing at either end of the clip restores the mounted pose. Tests check all [eight directions](../tests/render/goldens/saddle.png), save and checkpoint behavior, and 58 fence and arch positions against a single-quad reference. Standing beside the horse is a stationary pose. M26.4 adds independent control and ownership to the gameplay prefab.

### M21.5 Animation production test
- **Goal** · Export a second actor through the documented Aseprite workflow. Optionally compare an orthographic Blender export using the same pivot and channel rules.
- **Depends on** · M21.4.
- **Done when** · A different artist can add the actor without engine code. A contact sheet exposes every direction, equipment layer and attack frame. Record the asset memory cost.
- **Done:** [PR #152](https://github.com/obskure00/ObskurEngine/pull/152). [Sedge](../art/actors/README.md) adds two editable Aseprite sources and a no-code preview in a fresh Millrace copy. The [contact sheet](../tests/render/goldens/sedge.png) covers eight explicit facings, four run and attack frames, six isolated layers and four riding poses. Each grid decodes to 397,824 RGBA8 bytes. The Windows walkthrough caught a continuous stride, swapped hands and a sideways gaze. `PlayerControl.strideClip` now holds a planted frame on release. The body hides far equipment, the spear stays in the right hand and the south view faces the camera. Tests check those fixes, layer composition, attack events and malformed exports. The project owner tried running and attacking at `57fc101` and confirmed the corrected face, riding and both saddle transitions at `5c3436b` without engine edits. Dismount ends in a stationary pose until remount. M26.4 adds independent movement in Millrace. The isolated pose preview retains the stationary pair. The walkthrough used committed exports. A local Aseprite CLI re-export matched byte for byte.

### Repository review before M22

After M21.5, inventory all tracked source, tools, projects, content, tests, dependencies and build and CI configuration. Record the reviewed revision, coverage, evidence, file locations, impact, severity and a prioritized fix plan. Examine correctness, defensive safeguards, dependency management, module boundaries, ownership, maintainability and test gaps. Remediate confirmed issues through focused PRs with regression tests and the usual CI checks. Document remaining limitations and verify the fixes before M22. M28 remains the separate shipping milestone.

- **Done:** [Review log and fix plan](POST_M21_REVIEW.md). The review inventoried 1,138 files, checked module boundaries and addressed 16 findings. The log records test coverage, remaining static analysis warnings and limits of the manual review.
- [PR #153](https://github.com/obskure00/ObskurEngine/pull/153) keeps a live animator on a valid pose after a clip is shortened and verifies that completed attacks stay complete.
- [PR #154](https://github.com/obskure00/ObskurEngine/pull/154) validates save versions and world data before replacing live state, preserves legacy migration and bounds restored counters.
- [PR #155](https://github.com/obskure00/ObskurEngine/pull/155) restores file watching after a pending asset is replaced and handles decoder exceptions on both inline and worker paths.
- [PR #156](https://github.com/obskure00/ObskurEngine/pull/156) lets asset listeners finish queued loads, replace values and reacquire a released path safely.
- [PR #157](https://github.com/obskure00/ObskurEngine/pull/157) keeps unreadable preferences and slots from aborting startup or the load menu, preserves valid sibling preferences and stages writes per file.
- [PR #158](https://github.com/obskure00/ObskurEngine/pull/158) reports startup errors through the process exit code and rejects invalid manifests before window creation. Tests launch both stock and native players.
- [PR #159](https://github.com/obskure00/ObskurEngine/pull/159) limits CI tokens to reading contents, disables checkout credential persistence and pins actions. Tests check both workflows and the generated copy.
- [PR #160](https://github.com/obskure00/ObskurEngine/pull/160) retains the validated map through scene replacement and checks saved coordinates and random generator state before changing live players.
- [PR #161](https://github.com/obskure00/ObskurEngine/pull/161) validates saved level and XP, rejects non-finite class growth and preserves the correct XP remainder when an award crosses the signed integer limit.
- [PR #162](https://github.com/obskure00/ObskurEngine/pull/162) validates saved stat pairs, modifiers and active effects before replacing the scene. Tests reject 22 damaged snapshots and resume a timed poison effect through its last tick without duplicating damage.
- [PR #163](https://github.com/obskure00/ObskurEngine/pull/163) validates inventory counts before loading, preserves occupied slots when a bag shrinks and rejects sales that exceed purse or stock limits. Tests cover invalid bags, large party totals, exact payment capacity and restock dates.
- [PR #164](https://github.com/obskure00/ObskurEngine/pull/164) checks stack limits and currency categories on restore and during live edits. Tests preserve the party after incompatible changes, accept a corrected definition and clear an entire obsolete currency balance during legacy migration.
- [PR #165](https://github.com/obskure00/ObskurEngine/pull/165) reports the items and currency actually credited on quest completion. Tests compare inventory changes and pickup events with full, partial and zero credit. The quest tracker records any shortfall.
- [PR #166](https://github.com/obskure00/ObskurEngine/pull/166) shares checked text and binary reads across the engine and cooker. Tests cover directories in place of PNGs, shaders, translations and Tiled data, binary block boundaries and the cooker’s exit codes.
- [PR #167](https://github.com/obskure00/ObskurEngine/pull/167) checks templates before copying, stages new projects and replaces cooked files individually. Tests verify retries, occupied staging paths and preservation of existing Tiled and translation output when cooking fails.
- [PR #168](https://github.com/obskure00/ObskurEngine/pull/168) checks palette dithering and restoration in one graphics context. The test retains both pixel comparisons and checks for GL errors, catching 14 invalid timer queries in the previous fixture.

---

<a id="m22"></a>

## M22 · Combat feel and effects

**Acceptance** · A player can learn and defeat a two-phase enemy from visible and audible cues with optional feedback disabled.

### M22.1 Action timing
- **Goal** · Expose anticipation, active frames, recovery, combo branches, dodge windows, stagger and parry timing through ability records and animation events.
- **Depends on** · M21.5.
- **Done when** · Boundary tests cover one tick before, on and after a parry. Cancelling an attack never grants a free hit or double charge.
- **Done:** [PR #169](https://github.com/obskure00/ObskurEngine/pull/169). [Ability records](ARCHITECTURE.md#action-timing-m221) use timed phases or animation markers to open dodge and parry windows. Parrying can stagger the attacker. Recovery accepts listed combo branches after cost and cooldown checks. Cancellation closes swings and discards pending markers while keeping committed costs and launched effects. Tests cover adjacent ticks, a one-tick keyboard block, interrupted casts, rejected and accepted follow-ups and project validation. Defensive windows apply to all incoming hits, including projectiles.

### M22.2 Enemy intent
- **Goal** · Tie perception and brain states to interruptible wind-ups, ground indicators, target selection and phase changes. Show intent and actual hit shapes in the combat panel.
- **Depends on** · M22.1.
- **Done when** · An attack shown as avoidable can be dodged along its marked boundary. A stunned caster cannot leave an invisible active attack.
- **Done:** [PR #170](https://github.com/obskure00/ObskurEngine/pull/170). [Enemy intent](ARCHITECTURE.md#enemy-intent-m222) locks area attacks to their marked ground position, shows melee and ranged aim and adds attack geometry to the Combat panel. Tests cover the contact boundary, a sidestep outside it, target changes, interrupted swings and camera movement. The aim line shows the initial direction only. Released projectiles continue independently.

### M22.3 Effects editor
- **Goal** · Preview weapon trails, directional impacts, casting particles, decals and death effects with timeline scrubbing, attachment selection and bounded emitter counts.
- **Depends on** · M22.2.
- **Done when** · Save and reload a reusable impact preset. A paused or skipped sequence releases emitters, and repeated casts respect the configured cap.
- **Done:** [PR #171](https://github.com/obskure00/ObskurEngine/pull/171). The [Inspector effects preview](ARCHITECTURE.md#combat-effects-preview-m223) adds trails, directional impacts, casting particles, ground decals and death bursts. Scrub a selected attachment and save or load a named JSON preset. Tests cover mirrored sockets, missing frames, invalid files, bounded repeated casts, deterministic scrubbing and emitter cleanup. The preview runs independently of the live encounter.

### M22.4 Feedback and accessibility
- **Goal** · Coordinate hit-stop, camera impulses, sound layers, controller vibration and flash intensity. Offer reduced motion and flash controls, with cues independent of colour.
- **Depends on** · M22.3.
- **Done when** · Run the same encounter with all optional feedback off and on. Damage, timing and AI decisions agree and the player still receives each required warning.
- **Done:** [PR #172](https://github.com/obskure00/ObskurEngine/pull/172). [Combat feedback controls](ARCHITECTURE.md#combat-feedback-m224) save reduced motion, flash strength, impact sounds and opt-in vibration. Melee, projectile and area attacks have distinct warning sounds and visible markers. A guardian test compares decisions, damage, hit-stop and scene state on every tick with optional feedback on and off. Other tests exercise the mixer, virtual gamepad, settings and flash pixels. Physical controller feel remains unverified.

### M22.5 Encounter review
- **Goal** · Build a melee and ranged approach to the same guardian. Include a training reset, a deterministic recording and a short playtest with someone unfamiliar with the fight.
- **Depends on** · M22.4.
- **Done when** · Record how the player identified each wind-up, avoided it and understood a death. Resolve unfair hits and preserve regression inputs for both phases.
- **Done:** [PR #173](https://github.com/obskure00/ObskurEngine/pull/173). [Ashbell Training](../games/belfry/README.md) adds a two-phase guardian, a close thrust, a ranged bolt, timed dodges and retries. The first playtester reported that dodging appeared broken and requested cursor aim, configurable evasions and clearer contact feedback. The player confirmed mouse aim and movement on `9caaec5` but reported delayed dodging. Ashbell now lets Dodge interrupt either attack immediately, moves along the displayed facing and protects for the same nine ticks. Games choose the interrupt rules, timing and travel. Bolts lock to the mouse on press and feedback distinguishes hits dealt from hits taken. Tests cover dodge travel and collision, aim during movement, feedback, committed attacks under incoming fire and resets after a live shot, death and victory. Two victory recordings exercise both phases. After playback began waiting for initial assets, 80 standalone runs matched all checkpoints across two resolutions. Tests confirm immediate movement, protection through tick nine and damage on tick ten. On `6270161` the player recognized the ground circle and line, dodged clear and attributed a death to mistiming the dodge. They found both attacks fair.

---

<a id="m23"></a>

## M23 · HUD and interface production

**Acceptance** · The full game loop works with keyboard, mouse or controller at both art scales and in both sample languages.

### M23.1 Independent UI scale
- **Goal** · Separate world and interface coordinates, safe areas, font selection and pointer conversion. Support integer pixel fonts and higher-resolution interface art.
- **Depends on** · M22.5.
- **Done when** · At 1080p, 1440p and a narrow window, changing UI scale leaves the world camera fixed and hit targets aligned with the visible controls.
- **Done:** [PR #174](https://github.com/obskure00/ObskurEngine/pull/174). [Independent interface scale](ARCHITECTURE.md#independent-interface-scale-m231) adds Auto and integer UI sizes, safe margins, locale and theme font fallback, and device-pixel picking. The HUD, minimap, menus and dialogue adapt without moving the world camera. Render tests check clicks against displayed controls at 1920 × 1080, 2560 × 1440 and 683 × 501, separate adjacent device pixels in Ashbell, and resize during dialogue and a dissolve. Settings tests cover controller input, restart and malformed values.

### M23.2 Visual layout editor
- **Goal** · Expose anchors, containers, constraints, nine-slice frames, styles, reusable components and state previews. Save editable layouts through M19 transactions.
- **Depends on** · M23.1.
- **Done when** · Recreate the portrait frame, quest panel and four ability slots in the editor. Undo a theme change and reopen to the same layout.
- **Done:** [PR #175](https://github.com/obskure00/ObskurEngine/pull/175). The [HUD layout editor](ARCHITECTURE.md#176-hud-layout-editor) adds a draggable preview, hierarchy, anchored and stacked containers, size constraints, reusable components, theme colours and nine-slice frames. It saves project `hud.json` through the M19 transaction code. Tests build the portrait, quest and four slots, undo a drag and theme change, reopen the saved layout and check all three preview states. They also cover invalid layouts, interrupted writes and competing edits. M23.3 connects the preview to gameplay.

### M23.3 Live data bindings
- **Goal** · Connect portrait, resources, target bar, quest text, ability icons, charges and radial cooldowns to the runtime. Preview empty, full, long-text and missing-icon states.
- **Depends on** · M23.2.
- **Done when** · Swap party leader and complete a quest during an ability cooldown. No widget shows stale data after the change or a reload.
- **Done:** [PR #176](https://github.com/obskure00/ObskurEngine/pull/176). [Live HUD bindings](ARCHITECTURE.md#177-live-hud-bindings) connect the party portrait, health, mana, target, tracked quest and up to eight ability slots. The editor previews missing art, long text and empty or full values. Games can supply portraits and charge counts. Tests switch leaders and complete a quest during a cooldown, remove a target, replace missing art, reload and remove the layout, and check radial coverage and fallback behaviour.

### M23.4 Inventory and navigation
- **Goal** · Support drag-and-drop, equipment comparison, tooltips, quick slots, controller focus and remappable prompts. Give every drag action a keyboard and controller equivalent.
- **Depends on** · M23.3.
- **Done when** · Buy, equip, compare, assign, sell and cancel with each input device. A rejected transfer leaves counts, money and equipment unchanged.
- **Done:** [PR #177](https://github.com/obskure00/ObskurEngine/pull/177). [Inventory navigation](ARCHITECTURE.md#inventory-navigation-m234) adds drag-and-drop between occupied stacks, equipment comparisons, item descriptions and two saved consumable shortcuts with remappable prompts. Keyboard and controller users can pick up and place items with separate presses. Render tests drive purchases, sales, comparisons, assignment, equipment changes and cancellation with mouse, keyboard and simulated gamepad input. Regression tests cover stale drags, cross-page moves, missing item records, failed equipment exchanges, saved assignments and menu input isolation.

### M23.5 Accessibility review
- **Goal** · Test text size, long German labels, high contrast, alternative icons, subtitles and reduced motion. Store preferences separately from character saves.
- **Depends on** · M23.4.
- **Done when** · Finish the sample using only a controller and repeat with keyboard-only navigation. Review screenshots for clipping, focus visibility and readable text over the glowing tree.
- **Done:** [PR #178](https://github.com/obskure00/ObskurEngine/pull/178). [Accessibility preferences](ARCHITECTURE.md#accessibility-preferences-m235) add high contrast, numbered ability slots and docked NPC subtitles. Live language changes refresh scale and margin labels. Tests drive The Hollow Bell through death, Continue and credits with keyboard-only English controls and simulated controller-only German controls with reduced motion. The authored story remains in English. Restart, malformed preferences and character save isolation are covered. [Classic and Dense review frames](../art/courtyard/README.md#accessibility-review) show German text and focus over a bright tree at dusk. Physical controller testing remains open.

---

<a id="m24"></a>

## M24 · Visual RPG authoring

**Acceptance** · A designer authors a branching encounter and its rewards, previews both outcomes and fixes a broken reference without C++ or a restart.

### M24.1 Record relationships
- **Goal** · Extend the database with dependency inspection, reference pickers and previewable rename transactions. Preserve inheritance. Flag dynamic Lua and Ink references for manual review.
- **Depends on** · M23.5.
- **Done when** · Rename a reward referenced by a quest, enemy and shop. Inspect the proposed diff, undo it and validate both versions without losing unrelated fields.
- **Done:** [PR #179](https://github.com/obskure00/ObskurEngine/pull/179). The [Relationships tab](ARCHITECTURE.md#178-record-relationships) follows incoming uses and edits individual reference tokens. A five-file test renames a bell used in a quest, an enemy’s nested loot table and a shop, checks the preview and both validated versions, undoes the rename, then saves and reopens it. Inheritance, field order, prices, flags and quoted text survive. Lua and Ink require manual review. Save tests cover outside edits, rollback and existing recovery files.

### M24.2 Actors and abilities
- **Goal** · Combine character, enemy, ability and equipment forms with the M21 animation preview and M22 test arena. Expose loot probabilities, formulas and AI transitions.
- **Depends on** · M24.1.
- **Done when** · Create a new enemy, give it a cast and a drop, then compare the predicted damage and loot distribution with deterministic trial runs.
- **Done:** [PR #180](https://github.com/obskure00/ObskurEngine/pull/180). [Actor trials](ARCHITECTURE.md#179-actor-trials) connect the database forms, animation timeline and isolated combat arena. Tests exercise both Warden phases and [a new caster](../games/belfry/README.md#try-a-new-caster-in-the-editor) built from unsaved records. A levelled, equipped target takes 11.25 expected damage per contact. Two nested rolls give a 43.75% chance of receiving gems. Tests compare both forecasts against 10,000 seeded samples, repeat the run and check save and reopen. Contact is assumed. The trial excludes prefab logic, scripts and animation events.

### M24.3 Quest and dialogue flow
- **Goal** · Visualise prerequisites, branches, objectives, failure and rewards over existing records. Preview compiled Ink with sample world values, locales and choice history. Keep Ink source editable in Inky.
- **Depends on** · M24.2.
- **Done when** · Trace two endings. Detect an unreachable stage, an unknown knot and a duplicate reward. Preview leaves live saves and quest counters untouched.
- **Done:** [PR #181](https://github.com/obskure00/ObskurEngine/pull/181). [Quest flow](ARCHITECTURE.md#1710-quest-and-dialogue-flow) traces stage conditions, branches, failure and rewards and opens the related forms. Tests catch a skipped stage, a bad knot and duplicate rewards. Two Mira endings exercise sample values, English and German keys, choice history and restart. Additional tests cover quest success and failure, unchanged live counters, saves and Ink files, and mouse interaction. Script-only paths need manual review.

### M24.4 Cutscene and sound timeline
- **Goal** · Create tracks for camera, movement, animation, speech, fades, music, ambience and sound cues. Compile to the existing director operations. Define skip behaviour at choices and irreversible actions.
- **Depends on** · M24.3.
- **Done when** · Play, skip and restart a sequence. Each path gives the intended reward once, restores camera and input, and stops temporary audio.
- **Done:** [PR #182](https://github.com/obskure00/ObskurEngine/pull/182). The [timeline editor and director](ARCHITECTURE.md#1711-cutscene-and-sound-timeline) compile ten tracks into fixed-step cues. The [welcome sequence](../games/sample/timeline-welcome.json) waits for a decision from the player even on skip. Tests play, skip and restart, verify one grant per world, check Oda’s destination, restore the camera, controls and animation, and stop only the sequence’s voices. They also cover invalid drafts, concurrent edits, recovery and Lua command failure. Other scripted side effects still need their own replay rules.

### M24.5 Designer acceptance
- **Goal** · Expand the M15 walkthrough to create a quest giver, a combat objective, a conditional merchant reward and an alternate peaceful route. Link validation errors back to the responsible form.
- **Depends on** · M24.4.
- **Done when** · A fresh copy passes validation. A second designer completes both routes, fixes a deliberately broken reference and submits only content changes.
- **Done:** [PR #183](https://github.com/obskure00/ObskurEngine/pull/183). [The Reed Road](DESIGNER_WALKTHROUGH.md#the-reed-road) adds Nera, a slime objective, a potion trade for a peaceful outcome and a conditional market reward. The Database lists problems and links each identifiable record to its form. A fresh copy passes validation. Automated tests repair a broken shop reference, exercise both routes through the player, claim a single free pin and verify the stock after save and reload. The project owner approved M24.5 on `91b2fac` after validating 36 files on Windows with zero errors or warnings. The route and repair evidence comes from automated tests. The content archive round trip was tested locally. No separate designer archive was submitted.

---

<a id="m25"></a>

## M25 · Large worlds and persistent state

**Acceptance** · Repeated travel through a connected region preserves world changes and returns memory to a documented steady range.

### M25.1 World scale experiment
- **Goal** · Measure a chain of finite Tiled maps with dense vegetation, enemies and interior transitions. Compare ordinary warps, neighbour preloading and chunk streaming. Decide whether E8 is justified by measured stalls or memory pressure.
- **Depends on** · M24.5.
- **Done when** · Record load latency, worst frame, resident bytes and target hardware. Choose the simplest approach that supports the intended region and document the threshold for revisiting it.
- **Done:** [PR #184](https://github.com/obskure00/ObskurEngine/pull/184). The [world scale experiment](WORLD_SCALE.md) compares whole maps, one preloaded neighbour and a single 32 × 32 section at a time. Nine measured Release laps per policy on Linux llvmpipe gave worst arrival times of 175.39, 33.89 and 68.96 ms. Smaller sections saved about 8 MiB but cost more total crossing time. Keep finite maps with optional preloading. Revisit E8 at the documented latency or memory thresholds. The window uses discrete swaps. Target laptop measurements remain outstanding.

### M25.2 Loading and unloading
- **Goal** · Decode assets off-thread and activate them at a controlled simulation boundary. Track shared assets, cancellation and renderer ownership. Add chunk residency only if selected above.
- **Depends on** · M25.1.
- **Done when** · Reverse direction during loading, cancel a transfer and inject a missing asset. The previous map remains playable and no stale GPU handle or body is accessed.
- **Done:** [PR #185](https://github.com/obskure00/ObskurEngine/pull/185). [Prepared travel](ARCHITECTURE.md#preparing-a-destination) stages one finite map, its prefabs and reflected assets. Games can replace, cancel or queue it for the next fixed step. Render tests reverse direction, cancel before and after queueing, invalidate files, reject missing assets and oversized images, and verify shared sprite and physics lifetimes. Scripts and dynamic spawns still resolve during play. Existing warps retain their timing.

### M25.3 Cross-region behaviour
- **Goal** · Represent exits as a route graph. Resolve companion arrival, NPC schedules, shop restocks and quest timers from stable IDs and elapsed world time. Define what freezes off-screen.
- **Depends on** · M25.2.
- **Done when** · Visit three regions in different orders across midnight. Each scheduled NPC has one location, each shop restocks once and companions rejoin without duplicate actors.
- **Done:** [PR #186](https://github.com/obskure00/ObskurEngine/pull/186). [Cross-region behaviour](ARCHITECTURE.md#cross-region-behaviour) adds a directed exit graph, cook validation, daily NPC itineraries, companion identity checks and saved quest deadlines. The three-map fixture travels both orders across midnight, checks a single porter and companion, buys stock from three daily shops and revisits each twice. Unit tests cover invalid routes and schedules, deadline replacement and expiry without rewards. Off-screen actors do not simulate. Regional prefab loading can block on first use.

### M25.4 Campaign saves
- **Goal** · Add character profiles, backup generations, integrity checks and migration fixtures. Persist encounter checkpoints and explicit script resume markers. Define recovery for removed content and interrupted transitions.
- **Depends on** · M25.3.
- **Done when** · Restore an older save, a truncated newest slot and a mid-encounter checkpoint. A failed migration preserves the original and recovery never grants a reward twice.
- **Done:** [PR #187](https://github.com/obskure00/ObskurEngine/pull/187). [Campaign saves](ARCHITECTURE.md#campaign-saves) isolate character profiles and retain two backup generations. v3 adds disk checksums and checkpoint data for active map spawners. Fresh encounters now roll their own group size even on persistent spawners. Games can dispatch a saved script label. Tests cover v1 and v2 migration, a truncated slot and damaged backup, unsupported versions, interrupted transfers and a two-enemy fight restored twice with one survivor and no repeat reward. Enemy AI paths, loose drops and script stacks remain transient.

### M25.5 Travel endurance test
- **Goal** · Automate 100 crossings with deaths, saves, party changes, weather and returns to a looted map. Log live resources, memory and transition times after warm-up.
- **Depends on** · M25.4.
- **Done when** · No growth in retained maps, listeners or orphaned entities. Resident memory remains within the documented envelope and repeated visits preserve chests, doors and quest outcomes.
- **Done:** [PR #188](https://github.com/obskure00/ObskurEngine/pull/188). The [endurance test](WORLD_SCALE.md#travel-endurance) measures 100 crossings after warm-up, including ten death recoveries, companion changes, rain, indoor shelter and return visits to a looted town. Three Linux software-rendered runs kept one active map, stable resources and the saved chest, door and quest state. Peak RSS grew by at most 303,104 bytes over the warm baseline. The driver rejects missing destinations, counter drift and memory overruns.

---

<a id="m26"></a>

## M26 · Optional RPG modules

**Acceptance** · Two projects use different module combinations. Disabling a module leaves the core sample playable and validation explains every missing dependency.

### M26.1 Module boundaries and skills
- **Goal** · Define optional feature registration, save namespaces and dependency checks. Implement a small skill tree with prerequisites, spending and refund rules over the existing progression system.
- **Depends on** · M25.5.
- **Done when** · Reject cycles and double spending. A refund restores the correct stats and a save made before skills existed loads with documented defaults.
- **Done:** [PR #189](https://github.com/obskure00/ObskurEngine/pull/189). [Optional skills](PROJECT_RUNTIME.md#optional-skills) share the manifest dependency checks and require only stats. A three-node example spends level points and refunds leaves. Tests cover cycles, duplicate purchases, incompatible live edits, upgrading a v2 save, travel, repeated loads and refunds that preserve equipment. Party saves store learned IDs under `modules.skills`. Games provide their own purchase UI and controls.

### M26.2 Reputation and companions
- **Goal** · Extend factions with persistent standing and companion reactions. Expose conditions for Ink, vendors and quests. Distinguish temporary hostility from campaign consequences.
- **Depends on** · M26.1.
- **Done when** · Resolve a dispute two ways. A companion and vendor respond consistently after travel and reload, with an explicit recovery path if a quest giver leaves.
- **Done:** [PR #190](https://github.com/obskure00/ObskurEngine/pull/190). [Reputation](PROJECT_RUNTIME.md#reputation-and-companions) shares faction thresholds across Ink, stock, quest objectives, companion reactions and regional visitors. The ferry dispute tests pay and seizure through travel and reload. Repayment at the council brings the ferryman back to finish the quest. Actor-specific hostility affects sight, melee and projectiles and expires on reload. Games decide which actions change standing and how to offer restitution.

### M26.3 Crafting and economy
- **Goal** · Add a bounded E12 example with gathering nodes, a recipe, ingredient consumption and a merchant price modifier. Share inventory transactions with shops.
- **Depends on** · M26.2.
- **Done when** · Insufficient capacity or ingredients cancel the whole operation. Reopening a save cannot duplicate materials or reset a harvested node early.
- **Done:** [PR #191](https://github.com/obskure00/ObskurEngine/pull/191). The optional [marsh example](PROJECT_RUNTIME.md#crafting-and-gathering) gathers reeds and flax, weaves a basket and changes merchant prices on market day. Shops and crafting stage inventory changes together. Tests cover missing ingredients, full bags, price flags, editor renames, repeated loads before and after weaving and two independent harvest deadlines. The game places the sites and controls interaction through Ink or native code.

### M26.4 Mount gameplay
- **Goal** · Build the E18 riding subset on M21. Add ownership, summon, mount, steer, collision clearance and safe dismount. Define where riding is forbidden. Treat mounted combat as a separate optional decision.
- **Depends on** · M26.3.
- **Done when** · Ride between regions, approach a low arch and attempt a blocked dismount. On clear ground, dismount, walk away while the horse stays put, save, reload, return and remount the same horse. The rider remains controllable and the horse has one persistent identity.
- **Done:** [PR #192](https://github.com/obskure00/ObskurEngine/pull/192). [Personal mounts](PROJECT_RUNTIME.md#personal-mounts) give Millrace a steerable mare and matching eight-way Sedge art. E dismounts on clear ground and remounts nearby. Walking away leaves the horse in place. The 2 key calls it back. A stock-player test crosses regions, stops at a low arch, blocks a landing during the animation, walks under the arch, saves, reloads and returns to the same horse. It also checks indoor and no-riding maps, failed summons, duplicate identities and missing assets. Portable saves store the horse on the player. The parked sprite is passable. Mounted combat and autonomous horses remain outside this subset.

### M26.5 Module compatibility
- **Goal** · Test the base project with all extensions off and a second project with selected modules enabled. Document how to remove a feature from a project that already has saves.
- **Depends on** · M26.4.
- **Done when** · Both projects validate and replay. A character can carry an earned skill, reputation change, crafted item and mount across a save boundary without coupling unrelated modules.
- **Done:** [PR #193](https://github.com/obskure00/ObskurEngine/pull/193). Courtyard with all extensions off and a staged Millrace guild project validate and replay the same 60 input ticks in fresh engines. Each replay matches its original simulation hash and save payload. Two slot loads preserve Aim, endorsement, the woven basket, gathering deadlines and the parked mare. [Conversion tests and guidance](PROJECT_RUNTIME.md#module-compatibility-and-save-conversion) cover retiring each feature separately, rejecting incompatible snapshots before replacing the live game and keeping unrelated progress. The guild job uses a test-only native binding.

---

<a id="m27"></a>

## M27 · The Silent Chapel reference game

**Acceptance** · An independent creator changes an encounter using the public tools, then plays the finished game from title to credits in both visual styles.

### M27.1 Production brief
- **Goal** · Expand the M17 courtyard into a compact original game with an approach, chapel interior, crypt and return route. Define the quest branches, art list, sound cues, licences and expected play time before full production.
- **Depends on** · M26.5.
- **Done when** · Every required asset has a source, owner, export recipe and acceptance image or audio cue. Both routes are playable with temporary art and no game-specific engine changes.
- **Done:** [PR #194](https://github.com/obskure00/ObskurEngine/pull/194). The [production brief](../art/chapel/BRIEF.md) records the asset sources, rights limits, owners, export steps, sounds, timing targets and five reference views. [The Silent Chapel](../games/chapel/README.md) runs four new maps, the page quest and two endings in the stock player. Input tests reach credits with one seal after either sparing or defeating the Warden, and check refusal, skipped dialogue and a locked choice. Cook checks the intact project and a missing sprite. Art is temporary and play times are estimates.

### M27.2 Classic art pass
- **Goal** · Finish the 240×135 version with hand-clustered grass, irregular flagstones, two-faced walls, a restrained dusk palette, readable rider and distinct luminous branches.
- **Depends on** · M27.1.
- **Done when** · At 8× on 1080p, compare a still and a scrolling capture against the approved art direction. No edge shimmer, accidental seams or lost silhouettes remain on the route.
- **Done:** [PR #195](https://github.com/obskure00/ObskurEngine/pull/195). The [Classic pass](../art/chapel/CLASSIC.md) adds clustered grass and irregular paving with 46 joins, separately sorted chapel faces and collision, warm window bays, a mounted courier and luminous branches. The nave runner and crypt circle mark the two interiors. Five route views and the pan midpoint have golden tests. At 1920×1080 all 49 source frames retained exact 8×8 blocks and all 48 aligned depth comparisons passed. The still and movie record an implementer comparison with M17 on Mesa software rendering. Rill has one stationary pose.

### M27.3 Painterly art pass
- **Goal** · Use the higher-resolution target selected in M17. Add layered canopy, aged masonry, illuminated windows, drifting petals, mist, moving water and ornate HUD art. Share logical geometry and game records.
- **Depends on** · M27.2.
- **Done when** · Review matching camera positions in both styles. The player can find the same exits and read the same threats. Record frame time and texture memory at the densest view.
- **Done:** [PR #196](https://github.com/obskure00/ObskurEngine/pull/196). The [Painterly pass](../art/chapel/PAINTERLY.md) stages art and a framed HUD over the same maps, records and scripts. The 640×360 presentation uses a 960×540 world target with layered blossoms, slate and ivy, lit window tracery, petals, mist and moving water. Matched player tests cover both routes, the Warden’s circle and line, and readable quest prompts. The busiest route capture took 202.607 ms median with readback and 94,406,152 live texture bytes on Mesa llvmpipe. These are software measurements. One earlier map transfer exceeded 500 ms.

### M27.4 Complete campaign loop
- **Goal** · Connect the courier, merchant, guardian, peaceful alternative, death and Continue, accessibility settings and ending. Build all content in the stock player with records, maps, Ink, Lua and public tools.
- **Depends on** · M27.3.
- **Done when** · A clean profile can finish each route, save and return after a branch, and reach the correct credits. A validation run reports no missing assets or unresolved references.
- **Done:** [PR #197](https://github.com/obskure00/ObskurEngine/pull/197). The [campaign walkthrough](../games/chapel/README.md#walkthrough) connects Rill's five coins, Nell's optional ribbon, the Scribe's promise and two epilogues before shared credits. Stock-player tests finished both routes in Classic and Painterly with and without the purchase. They reloaded both promises in fresh engines, checked accessibility preferences and recovered from a real defeat with Continue. An unfunded trade and repeat purchases grant nothing. Cook validated 47 files per style without errors or warnings and caught missing art and an unknown stock item. The Painterly restart pair is opt-in. These are software-rendered checks, with the independent trial still ahead.

### M27.5 Independent production trial
- **Goal** · Give a designer the project and working notes. Ask them to add a side room, a new NPC and a reward. Classify issues as tool defects, missing documentation or content work. Keep Hollow Bell as a small regression fixture.
- **Depends on** · M27.4.
- **Done when** · A second person completes the change without private engine knowledge. Commit the reproducible routes, before-and-after captures, unresolved limitations and the release candidate content list.
- **Done:** [PR #198](https://github.com/obskure00/ObskurEngine/pull/198). The [designer exercise](../art/chapel/trial/README.md) creates both styles from a room plan. The [trial record](../art/chapel/trial/RECORD.md) lists the content, comparison frames and limits. Developer tests validated both 52-file projects, collected the gift once across visits and finished both endings in both styles. On Windows the creator built [Doom](../art/chapel/trial/doom.json) with guidance, validated both projects and confirmed the Classic peaceful route and Gerd's one-time gift. In Painterly the creator defeated the Warden and reached *The Broken Oath*. Slow second returns on the software renderer remain recorded for the post-M27 review.

---

<a id="m28"></a>

## M28 · Hardening, profiling, packaging and documentation

**Acceptance** · Meet §19 on reference hardware, verify the approved higher-resolution budgets and ship tested desktop packages and reproducible guides from a clean checkout.

### M28.1 Tracy profiling
- **Goal** · Add optional development CPU and GPU zones for fixed phases, RPG systems, resource loading, editor and render passes. Capture the M25 endurance route and both M27 art sets.
- **Depends on** · M27.5.
- **Done when** · The traces identify time per pass and system, allocations and stalls. Shipping binaries contain no editor or profiling dependency.
- **Done:** [PR #211](https://github.com/obskure00/ObskurEngine/pull/211). Opt-in Tracy 0.15.1 records all twelve fixed phases, individual systems, worker loading, editor and render passes, arena growth, texture storage and waits. The [capture record](PROFILING.md#m281-capture-record) covers 120 endurance crossings, both endings in both Chapel styles and an editor frame. All 1,028 presented frames have matching CPU and OpenGL pass counts. Release builds exclude Tracy and ImGui. These are llvmpipe coverage checks. Apple captures are CPU-only and the texture ledger measures requested storage, leaving hardware budgets and residency for M28.2.

### M28.2 Performance and reliability pass
- **Goal** · Check every §19 target, including zero steady-state engine heap allocations, and the M17 profile budgets. Profile physical texture residency on representative hardware where supported, documenting tool limitations separately from M17.4 allocation counts. Run sanitizers, repeated launches, device and display changes, low-storage saves, damaged content and long campaign sessions.
- **Depends on** · M28.1.
- **Done when** · Publish hardware, build flags, test data, frame distributions and peak memory. Meet every agreed budget, resolve release blockers and keep reproducers for fixed crashes and corrupted saves.

### M28.3 Packed asset archive
- **Goal** · Implement shipping VFS archives and `obskur_cook archive`. Build a deterministic manifest, validate checksums, include transitive engine assets and reject missing files, path collisions and unsafe paths.
- **Depends on** · M28.2.
- **Done when** · Build twice from clean directories and compare archive hashes. Loose and packed content give identical gameplay replays. A damaged archive fails with a useful diagnostic.

### M28.4 Desktop packaging
- **Goal** · Implement `obskur_cook package <project>` for a Windows zip or installer, a macOS app with signing hooks and a Linux AppImage. Include the shipping player, archive, icons, metadata, licences and required runtime libraries.
- **Depends on** · M28.3.
- **Done when** · CI publishes artifacts with checksums. On clean machines without the SDK or source tree, launch each package from a read-only install, change settings, save, exit and resume.

### M28.5 Sample and template release checks
- **Goal** · Finish stock screen themes, options, credits and accessibility defaults. Refresh the starter template, validate a newly generated project and run full sample routes on Windows, macOS and Linux using graphics-capable runners where required.
- **Depends on** · M28.4.
- **Done when** · Record the actual package and replay results on each OS. Test an upgrade from the previous save fixture. An unavailable runner stays an explicit verification gap.

### M28.6 API reference and guides
- **Goal** · Generate the public C++ reference from `include/obskur/`. Document Lua, Ink, schemas, Tiled, Aseprite, art profiles, editor workflows, migration, troubleshooting and packaging. Include a first-RPG tutorial and release notes.
- **Depends on** · M28.5.
- **Done when** · CI builds docs and checks links and examples. A new developer follows the tutorial from a clean checkout to a playable package. Publish the release checklist, compatibility matrix and known limitations with the artifacts.
