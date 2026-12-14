# ObskurEngine: Step-by-step roadmap

**Status:** draft for review, 2026-12-14. Built on `docs/ARCHITECTURE.md` v0.2. The milestones M0–M11 and their acceptance criteria come from §20. This file splits each milestone into steps, and each step is one pull request. It changes no architecture decision.

## How to use this plan

- Steps run strictly in order. Each one starts from the previous step's merged `main`.
- A step is **done** when its PR is merged and CI is green on Windows, macOS and Linux.
- The last step of every milestone also delivers that milestone's demo and checks its §20 acceptance criterion.
- Each step pins any new third-party library it is the first to need, in `cmake/Dependencies.cmake`, at the version in §5.1.
- Each step adds its debug panel to the ImGui overlay when it has state worth seeing (§20: "every milestone adds its debug panels").
- If a step turns out to need an architecture change, that change goes into `ARCHITECTURE.md` with a decision-log entry (§23) in the same PR.

Legend: ✅ done · ▶ next · (blank) not started

---

## M0 · Foundations

Acceptance (§20): builds on Windows, macOS and Linux; one unit test and one golden test pass in CI.

### ✅ M0.1 Build scaffold
- **Goal:** CMake 3.28 + Ninja presets, pinned SDL3 / GLM / EnTT / Box2D, committed glad GL 3.3 loader, module targets per §6.3, SDL main callbacks, `sandbox` window that clears, CI on four presets with a Linux Xvfb smoke run.
- **Depends on:** nothing.
- **Done:** PR #2, merged; all four CI jobs green on `main`.

### ▶ M0.2 Dev tooling and presets
- **Goal:** `dev` (release + editor) and `asan` presets, `cmake/Sanitizers.cmake`, `.clang-format`, `.clang-tidy`, `.gitattributes` (§16.1, §19).
- **Depends on:** M0.1.
- **Done when:** CI runs a Linux ASan + UBSan build and a clang-format check, both green.

### M0.3 Unit-test harness
- **Goal:** pin doctest; add the headless `obskur_tests` target linking only `obskur_sim`; wire CTest; CI runs the tests on all three operating systems (§16.2).
- **Depends on:** M0.1.
- **Done when:** a first real test (for example, `PhysicsWorld` creation and unit scale) passes in CI on all three operating systems.

### M0.4 Fixed-step loop
- **Goal:** `Loop::tick` with the accumulator, 250 ms clamp, 1/60 s step, `timeScale`, interpolation `alpha`, and `Engine::step(n)` (§7.1).
- **Depends on:** M0.3.
- **Done when:** unit tests with a fake clock cover step counts, the clamp and alpha; the sandbox runs on the loop.

### M0.5 Golden-image test harness
- **Goal:** pin stb (`stb_image`, `stb_image_write`); add `obskur_render_tests`: hidden window, `Engine::step(n)`, read back the framebuffer, compare against a committed PNG with a per-channel tolerance, an "update goldens" switch, and a diff image uploaded as a CI artifact on failure. Runs on Linux CI under Xvfb + llvmpipe (§16.2).
- **Depends on:** M0.3, M0.4.
- **Done when:** one golden test (the clear colour plus one solid rectangle) passes in CI, and a deliberately broken run fails with a readable diff.

### M0.6 ImGui overlay
- **Goal:** pin Dear ImGui (docking); add `obskur_editor` behind `OBSKUR_EDITOR` with the SDL3 + OpenGL3 backends; F1 toggles an overlay with FPS, a frame-time graph and fixed steps per frame (§15, D10).
- **Depends on:** M0.2 (dev preset), M0.4.
- **Done when:** the `dev` preset shows the overlay; release builds contain no ImGui symbols; CI builds the `dev` preset. **M0 acceptance met.**

---

## M1 · Pixel-perfect 2D

Acceptance (§20): texel-integrity test; 10k sprites in ≤ 3 draw calls.

### M1.1 gfx RAII layer
- **Goal:** RAII handles for buffers, VAOs, textures, framebuffers and programs; a GL state cache; `KHR_debug` labels and message callback; the shader preprocessor (`#include`, variant `#define`s, `330 core` preamble) (§6.4 `gfx`).
- **Depends on:** M0.5.
- **Done when:** preprocessor unit tests pass headless; the sandbox clear uses the new layer; no raw GL calls remain outside `gfx/`.

### M1.2 Low-resolution target and upscale
- **Goal:** the 640×360 render target and the upscale pass with `integer-letterbox`, `integer-expand` (default) and `fit` with sharp-bilinear; high-DPI via `SDL_GetWindowSizeInPixels` (§9.12).
- **Depends on:** M1.1.
- **Done when:** the scale calculation is a pure function with unit tests for all modes; goldens read the target *before* upscale.

### M1.3 Atlas pages and packing
- **Goal:** `2048×2048` texture-array pages, `stb_rect_pack` skyline packing, 1 px extrusion, `GL_NEAREST` only, and the per-page CPU alpha bitmask that picking will use later (§9.4).
- **Depends on:** M1.1.
- **Done when:** packing unit tests pass; a golden shows packed images sampled back exactly.

### M1.4 Instanced quad batcher
- **Goal:** the universal `QuadInstance` (§9.3) with integer `rect`, flip bits, tint; a render list with persistent grow-only instance buffers; batching by page.
- **Depends on:** M1.2, M1.3.
- **Done when:** the texel-integrity golden (random placements reproduce source texels exactly) passes, and a 10k-sprite scene reports ≤ 3 draw calls.

### M1.5 Camera
- **Goal:** `pixel` and `smooth` camera modes, the (W+2)×(H+2) smooth target with the fractional offset applied in upscale, and the world-anchored dither origin uniform (§4.7).
- **Depends on:** M1.4.
- **Done when:** unit tests cover snapping; goldens cover both modes at fractional camera positions.

### M1.6 Placeholder art and M1 demo
- **Goal:** first `obskur_devart`: generated tiles and a 4-direction character as PNG + JSON from a curated palette (§13.3); `demo_m1` scrolls a 10k-sprite field.
- **Depends on:** M1.5.
- **Done when:** devart output is reproducible (same seed, same bytes); `demo_m1` runs on all three operating systems. **M1 acceptance met.**

---

## M2 · 3/4 projection and depth

Acceptance (§20): the §4.5 worked-example scenes pass as goldens.

### M2.1 Projection and nearness maths
- **Goal:** `core` functions for the oblique projection, nearness planes (flat, upright, general), the depth mapping, world-position reconstruction and the snapping rule (`y − z` rounded as one value), plus the matching GLSL include (§4.2–4.4, §4.7).
- **Depends on:** M0.3.
- **Done when:** unit tests reproduce every number in the §4.5 worked example, and reconstruct positions round-trip.

### M2.2 Depth in the sprite pipeline
- **Goal:** depth texture on the low-res target, per-instance nearness planes, `GL_LEQUAL`, upright and flat surface kinds, the ε = 0.5 foot bias, stable tie order, `depthBias` and the `overlay` layer (§4.3, §4.6, §4.7).
- **Depends on:** M1.4, M2.1.
- **Done when:** goldens of the §4.5 cases built from hand-placed quads pass (hero vs cliff face, hero on the upper level, hero behind the pillar).

### M2.3 Height grid and chunk geometry
- **Goal:** the runtime `TileMap` model in `sim/world` (floors, height, shape, terrain), 32×32 chunks, generated top surfaces and cliff faces with left/middle/right edge selection, static per-chunk instance buffers (§10.1, §10.2, §10.4).
- **Depends on:** M2.2.
- **Done when:** terrain-to-geometry unit tests pass headless; a golden of a two-level code-built map passes.

### M2.4 Ramps, stairs, block props and M2 demo
- **Goal:** ramps and stairs as general nearness planes; block props (flat top + upright front); the depth-offset-map shader variant writing `gl_FragDepth` (§4.6, §10.2). `demo_m2` shows a multi-level map with an overlay of nearness and height under the cursor.
- **Depends on:** M2.3.
- **Done when:** goldens for a ramp, a block prop and a depth-offset prop pass; all §4.5 goldens are green. **M2 acceptance met.**
- *Note:* §20 does not place block props and depth-offset maps in a milestone; they sit here because they extend the M2 depth rules.

---

## M3 · Simulation

Acceptance (§20): controllable character on multi-level terrain; physics height-rule suite green.

### M3.1 Core utilities
- **Goal:** seeded RNG, deterministic trig, assertions, frame arenas and pools (§6.4 `core`, §3 invariants 5 and 6).
- **Depends on:** M0.3.
- **Done when:** unit tests pass, including fixed-output checks of the RNG and trig that must match on all three operating systems.

### M3.2 Scene, systems and components
- **Goal:** `Scene`, `SystemContext`, the phase scheduler (§7.3), `entt::dispatcher` events, `PendingDestroy` cleanup, the `OBSKUR_COMPONENT` macro with `entt::meta`, and the core `Transform` (with its previous copy) and `Sprite` components (§7.2).
- **Depends on:** M0.4, M3.1.
- **Done when:** unit tests cover phase order, deferred destruction, event delivery and meta field enumeration.

### M3.3 Extraction and interpolation
- **Goal:** `extract(scene, alpha)` fills the render list in frame-arena memory with interpolation, snapping and culling; the renderer no longer touches the registry (§9.2).
- **Depends on:** M2.4, M3.2.
- **Done when:** a determinism golden passes (two runs give identical frames), and a test shows zero heap allocations per frame in extraction.

### M3.4 Input actions
- **Goal:** pin nlohmann/json; keyboard, mouse and gamepad via SDL3; actions and axes from a JSON binding file; edges latched per fixed step (§7.1).
- **Depends on:** M3.2.
- **Done when:** unit tests drive synthetic events through to `pressed`, `released` and `axis`.

### M3.5 Box2D integration
- **Goal:** the `Body` component, body creation and destruction via EnTT signals, Box2D move events writing `Transform.x/y`, terrain chain shapes per chunk from height contours, and the z-span side table for static shapes (§8.1).
- **Depends on:** M2.3, M3.2.
- **Done when:** unit tests confirm bodies follow Box2D, walls appear where the height grid changes, and chunk rebuilds replace their shapes.

### M3.6 Height-aware contacts and vertical solver
- **Goal:** the pre-solve rule, ground query, z gravity, step-up and step-down snapping, ledge policies and multiple floors (§8.2, §8.3, §10.6).
- **Depends on:** M3.5.
- **Done when:** the physics height-rule suite passes, with one test per row of the §8.2 table plus ramps, bridges and stacked floors.

### M3.7 3D triggers and queries
- **Goal:** sensor events filtered by z-span into `TriggerEnter` / `TriggerExit`; ray, shape and overlap queries with z filtering (§8.4).
- **Depends on:** M3.6.
- **Done when:** unit tests show a jump over a pressure plate does not trigger it, and queries respect height.

### M3.8 Controllable character and M3 demo
- **Goal:** a player-control system, camera follow with deadzone and lookahead, and a Box2D debug-draw panel annotated with z-spans; `demo_m3` puts a character on multi-level terrain.
- **Depends on:** M3.3, M3.4, M3.7.
- **Done when:** the character walks, jumps onto ledges and falls off cliffs in `demo_m3` on all three operating systems. **M3 acceptance met.**

### M3.9 Input recording and replay tests
- **Goal:** record input per fixed step; replay through `Engine::step` and compare frame hashes (§16.2 "Replays").
- **Depends on:** M3.8.
- **Done when:** a recorded `demo_m3` session replays to identical frame hashes in CI.

---

## M4 · Content

Acceptance (§20): a Tiled-authored map renders and reloads live, with an animated hero.

### M4.1 Asset manager and virtual file system
- **Goal:** typed `Handle<T>`, load groups, reference counts, the magenta-checker placeholder, a small `std::jthread` job system for decoding with GL uploads on the main thread, and the loose-folder VFS (§13.3, §7.1 threads).
- **Depends on:** M3.2.
- **Done when:** unit tests cover reference counting, placeholders on failure and async load completion.

### M4.2 Aseprite import and animation
- **Goal:** import exported JSON + PNG: tags as clips, directional sets with mirror rules, frame events, `pivot` / `hit:*` / `attach:*` slices and `@normal` / `@emissive` / `@depth` layers; the `Animator` component and system (§11, §13.2).
- **Depends on:** M4.1.
- **Done when:** import tests pass on committed fixture exports; a golden shows the right frame after `n` steps.

### M4.3 `obskur_cook aseprite`
- **Goal:** the cook tool that runs the Aseprite CLI to produce the committed PNG + JSON (§13.2).
- **Depends on:** M4.2.
- **Done when:** the tool re-exports the fixtures byte-for-byte on a machine with Aseprite installed (manual check; CI does not need Aseprite).

### M4.4 Tiled import and prefabs
- **Goal:** `.tmj` / `.tsj` into `TileMap`: Height, Ground/Decor and CliffFace layers; Entities via JSON prefabs with meta-applied properties; Collision objects with z-spans; per-tile collision and animation. Zones and Lights layers are parsed and stored for later milestones (§13.1).
- **Depends on:** M3.5, M4.1.
- **Done when:** import tests pass on fixture maps, and a golden of a Tiled map matches its code-built equivalent from M2.

### M4.5 Cliff rules and Tiled project export
- **Goal:** configurable cliff-face tile rules (§10.3); `obskur_cook tiled-project` generating custom property types from `entt::meta` (§13.1).
- **Depends on:** M4.4.
- **Done when:** cliff-rule unit tests pass; the generated project opens in Tiled 1.12 with component fields listed.

### M4.6 Hot reload and M4 demo
- **Goal:** mtime polling in dev builds; live reload of textures (re-packed in place), shaders and maps (§9.4, §13.1, §13.3). `demo_m4` loads a Tiled map with an animated hero.
- **Depends on:** M4.3, M4.5.
- **Done when:** saving the map in Tiled updates the running demo without a restart. **M4 acceptance met.**

---

## M5 · Lighting

Acceptance (§20): neutral-light identity holds; lighting goldens.

### M5.1 Pass list, G-buffer and composite
- **Goal:** the pipeline as a list of pass objects with named inputs and outputs; G-buffer A/N/E + depth with binary alpha; linear-space composite with exact sRGB decode and encode (§9.5, §9.6, §9.11).
- **Depends on:** M4.6.
- **Done when:** the neutral-light identity golden is bit-exact against source art.

### M5.2 Normal and emissive maps
- **Goal:** parallel material arrays, analytic default normals, tangent-to-world bases per surface kind, emissive output; devart gains analytic normal maps (§9.4, §9.6).
- **Depends on:** M5.1.
- **Done when:** goldens of the normal and emissive buffers pass.

### M5.3 Hemisphere ambient and sun
- **Goal:** the environment struct, hemisphere ambient, and a sun with configurable wrap from a fixed time of day (§9.7).
- **Depends on:** M5.2.
- **Done when:** lighting goldens pass for a few sun angles.

### M5.4 Point and spot lights
- **Goal:** the `Light` component, a light UBO, screen-quad bounds `[sx ± r] × [sy ± 2r]`, windowed falloff, flicker, banded specular, up to 128 lights (§9.7).
- **Depends on:** M5.3.
- **Done when:** goldens pass for a light at several heights; Tiled `Lights` objects spawn lights.

### M5.5 Light banding and dither
- **Goal:** intensity quantised to N bands with a world-anchored Bayer offset (§9.7).
- **Depends on:** M5.4.
- **Done when:** banding goldens pass, and a camera-scroll test shows the dither does not crawl.

### M5.6 Translucent forward pass
- **Goal:** far-to-near translucent instances, depth-tested without depth write, lit per instance from the same UBO (§9.9).
- **Depends on:** M5.4.
- **Done when:** goldens of smoke near a light pass.

### M5.7 Render debug panel and M5 demo
- **Goal:** the buffer viewer (albedo, normals, nearness, height, light), pass toggles and `GL_TIME_ELAPSED` timings (§9.12, §15 Render); `demo_m5` is a lit night scene.
- **Depends on:** M5.5, M5.6.
- **Done when:** all lighting goldens and neutral-light identity are green. **M5 acceptance met.**

---

## M6 · Shadows and grounding

Acceptance (§20): shadow goldens; GPU budget met on real hardware.

### M6.1 Contact and blob shadows
- **Goal:** the S buffer and flat ellipse decals at `groundZ`, multiplied in composite (§9.8).
- **Depends on:** M5.7, M3.6.
- **Done when:** goldens pass, including a character jumping off a cliff with its shadow on the ground below.

### M6.2 Silhouette shadows
- **Goal:** sprite alpha sheared onto the ground along the sun direction (§9.8).
- **Depends on:** M6.1.
- **Done when:** goldens pass for several sun angles.

### M6.3 Shadow heightfield
- **Goal:** the world-space `RG16F` heightfield around the camera, `GL_MAX` blending, chunk heights re-rasterised on change and `Occluder` footprints stamped each frame (§9.8).
- **Depends on:** M6.1.
- **Done when:** a golden of the heightfield debug view passes.

### M6.4 Ray-marched sun and light shadows
- **Goal:** 16–32-step ray march with Bayer-jittered start for dithered penumbrae; per-light opt-in (§9.8).
- **Depends on:** M6.3.
- **Done when:** shadow goldens pass, and the GPU budget in §17 is measured on real hardware. **M6 acceptance met.**

---

## M7 · Colour and atmosphere

Acceptance (§20): palette-closure test; day/night demo.

### M7.1 Palette mode
- **Goal:** `.hex` / `.gpl` loading, the 64³ OKLab nearest-colour LUT built on the GPU, world-anchored dither (§9.11).
- **Depends on:** M5.7.
- **Done when:** the palette-closure test passes; OKLab conversions are unit-tested.

### M7.2 Grading LUTs
- **Goal:** `1024×32` strip PNGs as 3D textures; blend of two LUTs (§9.11).
- **Depends on:** M7.1.
- **Done when:** an identity LUT leaves the frame bit-exact; grading goldens pass.

### M7.3 Time-of-day cycle and environment panel
- **Goal:** sun and moon path, ambient colours and LUT weights from time of day; environment JSON presets; the Environment panel (§9.7, §15).
- **Depends on:** M7.2.
- **Done when:** goldens pass at fixed times; presets round-trip through JSON.

### M7.4 Height fog and cloud shadows
- **Goal:** height fog from reconstructed z with noise drift; cloud shadows in the sun term, scrolled by wind (§9.10).
- **Depends on:** M7.3, M6.4.
- **Done when:** goldens pass.

### M7.5 Light shafts and backdrop layers
- **Goal:** authored shaft entities that fade with the sun; parallax backdrop layers at maximum depth (§9.10).
- **Depends on:** M7.3.
- **Done when:** goldens pass.

### M7.6 Bloom and M7 demo
- **Goal:** threshold and downsample/upsample bloom fed by emissive (§9.5); `demo_m7` runs a day/night cycle.
- **Depends on:** M7.4, M7.5.
- **Done when:** bloom goldens and palette closure stay green with bloom on. **M7 acceptance met.**

---

## M8 · Living world

Acceptance (§20): a forest-and-river showcase scene.

### M8.1 Particles
- **Goal:** CPU struct-of-arrays emitters (10k+), 3D motion with gravity, drag and ground collision; pixel or sprite particles, opaque or translucent (§11).
- **Depends on:** M5.6, M3.6.
- **Done when:** unit tests of the simulation and a particle golden pass.

### M8.2 Wind field and sway
- **Goal:** the wind field in `sim/fx`; whole-pixel per-row sway in the shader (§11).
- **Depends on:** M8.1.
- **Done when:** a golden shows rows shifted by whole pixels only (texel integrity holds).

### M8.3 Weather
- **Goal:** rain, snow and falling leaves; wetness darkening and specular (§9.10).
- **Depends on:** M8.2.
- **Done when:** goldens pass for each weather type.

### M8.4 Water and reflections
- **Goal:** the water material, animated water tiles, mirrored reflections with ripple, tint and fade (§11, §9.5 pass 5).
- **Depends on:** M8.2.
- **Done when:** reflection goldens pass.

### M8.5 Palette cycling and swaps
- **Goal:** up to 16 cycled key colours per table; per-entity key-colour swaps (§9.11).
- **Depends on:** M7.1.
- **Done when:** goldens pass at fixed times.

### M8.6 Occlusion reveal
- **Goal:** dither out `revealable` pixels nearer than the focus entity within a radius (§4.6).
- **Depends on:** M5.7.
- **Done when:** a golden of the player behind a canopy passes.

### M8.7 Zones and showcase scene
- **Goal:** zones from Tiled blending environment overrides by priority and fade distance (§10.5); the forest-and-river showcase.
- **Depends on:** M8.3, M8.4, M8.5, M8.6.
- **Done when:** walking into a zone blends light and grading smoothly in the showcase. **M8 acceptance met.**

---

## M9 · Game layer

Acceptance (§20): a small vertical-slice demo.

### M9.1 Audio core
- **Goal:** pin miniaudio; buses, a lock-free command queue, `AudioSource` with spatial playback relative to the camera (§11).
- **Depends on:** M3.2.
- **Done when:** unit tests of the command queue pass; sounds play spatially in a demo.

### M9.2 Music, ambience and reverb
- **Goal:** streamed music with crossfade, ambience beds by zone, low-pass for indoors, a Freeverb-style reverb node per zone (§11).
- **Depends on:** M9.1, M8.7.
- **Done when:** walking between zones crossfades ambience and reverb.

### M9.3 Pixel UI and fonts
- **Goal:** the UI target, BMFont and grid fonts with kerning, 9-slice panels, icons and bars, layout helpers (§12).
- **Depends on:** M5.7.
- **Done when:** UI goldens pass, and the UI stays pixel-locked with the smooth camera.

### M9.4 Dialogue text
- **Goal:** colour and wave markup; typewriter reveal with per-character events (§12).
- **Depends on:** M9.3.
- **Done when:** goldens at fixed steps pass.

### M9.5 Save and load
- **Goal:** meta-driven JSON serialisation, EnTT snapshots and Box2D snapshots (§7.2, D7, D8).
- **Depends on:** M3.9.
- **Done when:** save, load and continue gives the same frame hashes as an uninterrupted run.

### M9.6 Transitions, tweens and vertical slice
- **Goal:** the scene stack with transitions and spawn points; property tweens through meta (§11); the vertical-slice demo.
- **Depends on:** M9.2, M9.4, M9.5.
- **Done when:** the slice plays start to finish on all three operating systems. **M9 acceptance met.**

---

## M10 · Editor and scripting

Acceptance (§20): the vertical slice's door, quest and cutscene logic runs in Lua.

### M10.1 Editor shell, viewport and picking
- **Goal:** docking layout, viewport panel rendering the game to a texture, CPU picking via alpha bitmasks, console with filters (§15, §9.12).
- **Depends on:** M9.6.
- **Done when:** clicking a sprite selects the right entity, tested on overlapping sprites.

### M10.2 Entities and inspector
- **Goal:** filterable entity list, spawn from prefab, live meta-driven inspector, save back to prefab or environment JSON (§15).
- **Depends on:** M10.1.
- **Done when:** edits apply live and round-trip through the saved JSON.

### M10.3 Remaining panels
- **Goal:** Lights, Physics, Assets and Profiler panels, consolidating the debug panels added in earlier milestones (§15).
- **Depends on:** M10.2.
- **Done when:** every panel in the §15 table exists.

### M10.4 Lua runtime
- **Goal:** pin Lua 5.4.9 and sol2 3.5.0 behind `OBSKUR_SCRIPTING`; sandboxed libraries; `Script` component with lifecycle callbacks; seeded `math.random` (§14).
- **Depends on:** M9.6.
- **Done when:** binding tests pass; `io` and `os` are unreachable.

### M10.5 Bindings and coroutines
- **Goal:** entity handles, component access through meta, spawn and destroy, events, scene, input and audio; the coroutine scheduler with `wait`, `wait_until`, `say` and `move_to` (§14).
- **Depends on:** M10.4.
- **Done when:** a scripted cutscene test runs deterministically under `Engine::step`.

### M10.6 Script hot reload, REPL and scripted slice
- **Goal:** chunk hot reload keeping state; Lua REPL in the console; port the slice's door, quest and cutscene to Lua.
- **Depends on:** M10.3, M10.5.
- **Done when:** the slice plays with its logic in Lua. **M10 acceptance met.**

---

## M11 · Hardening and shipping

Acceptance (§20): all §17 budgets met on reference hardware.

### M11.1 Tracy profiling
- **Goal:** optional Tracy zones for CPU and GPU in development builds (§5.1).
- **Depends on:** M10.6.
- **Done when:** a Tracy capture of the slice shows phase and pass zones.

### M11.2 Performance pass
- **Goal:** meet every §17 budget; zero steady-state heap allocations per frame.
- **Depends on:** M11.1.
- **Done when:** measured results on reference hardware are recorded in the docs, all within budget.

### M11.3 Packed asset archive
- **Goal:** the shipping VFS mode reading one packed archive; `obskur_cook` builds it (§13.3).
- **Depends on:** M4.1.
- **Done when:** the slice runs from the archive with an identical replay hash.

### M11.4 Packaging
- **Goal:** Windows zip or installer, macOS `.app`, Linux AppImage, built as CI artifacts.
- **Depends on:** M11.3.
- **Done when:** each package launches the slice on a clean machine.

### M11.5 API docs and guides
- **Goal:** generated API reference for `include/obskur/`; Tiled, Aseprite and scripting guides (§19 `docs/`).
- **Depends on:** M11.4.
- **Done when:** docs build in CI. **M11 acceptance met.**

---

Extensions E1–E10 (§22) stay out of this plan.
