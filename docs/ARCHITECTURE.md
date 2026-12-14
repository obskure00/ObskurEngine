# ObskurEngine: Architecture

**Status:** design baseline v0.2. No engine code exists yet. v0.2 replaces the TypeScript/WebGL2 baseline (v0.1) with a C++20 stack. The projection, depth, rendering and lighting design carries over unchanged. Every later change to a decision in §2 gets an entry in the decision log (§23).

**Target:** an engine for detailed 2D pixel-art games with a fixed, elevated 3/4 top-down camera and an isometric-inspired orthographic projection. The look relies on high-resolution pixel art, intricate pixel clustering, carefully controlled palettes, atmospheric lighting and painterly pixel shading.

---

## 1. The target style, translated into engine requirements

| Visual trait | What it demands from the engine |
|---|---|
| **Fixed, elevated 3/4 camera; isometric-inspired orthographic projection** | A true 3D world model (x, y, z) behind a 2D image: height levels, cliffs, stairs, bridges, jumping and falling. Characters, props and terrain must occlude each other correctly at every pixel. The camera never rotates and has no perspective. |
| **High-resolution pixel art** | A fixed low-resolution framebuffer (default 640×360) where 1 art texel = 1 framebuffer pixel, then an integer upscale to the display. Large sprite and tile counts per frame. |
| **Intricate pixel clustering** | *Texel integrity*: sprites are never scaled, rotated or placed between pixels. All motion and deformation (wind, water ripple) works in whole-pixel rows, so hand-placed clusters survive intact. |
| **Carefully controlled colour palettes** | Palettes are first-class assets. Optionally, final output is quantised to the palette (nearest colour in OKLab plus ordered dither). Also needed: grading LUTs, palette cycling and palette swaps. |
| **Atmospheric lighting** | Per-pixel dynamic lighting at framebuffer resolution: hemisphere ambient, sun/moon tied to time of day, point and spot lights with real height, emissive pixels, shadows, height fog, cloud shadows, light shafts, bloom and weather. |
| **Painterly pixel shading** | Optional normal and emissive maps per sprite. Light falls off in bands with dithered transitions instead of smooth gradients. Cool ambient and warm key light give hue-shifted shading. Colour grading. Neutral lighting never alters the artist's pixels. |

Everything below exists to serve these six rows.

---

## 2. Key decisions

| # | Decision | Chosen | Alternatives considered | Rationale |
|---|---|---|---|---|
| D1 | Language and platforms | **C++20** for all engine and core game logic. Targets: Windows, macOS, Linux desktop. | C++17; Rust | C++20 is the project requirement. Concepts, `std::span`, designated initialisers and `std::format` remove most boilerplate. EnTT 4 requires C++20 anyway. C++ modules are not used, because tooling support across MSVC, Clang and GCC with CMake is still uneven. |
| D2 | Platform layer | **SDL3** for window, OpenGL context, input, gamepads, timing, filesystem paths, file dialogs, and the main-loop callbacks | GLFW + custom code | One library covers everything the platform layer needs, gamepad mappings included. SDL's main callbacks also keep an Emscripten or web port open. |
| D3 | Graphics API | **OpenGL 3.3 core**, restricted to the subset that OpenGL ES 3.0 and WebGL2 also have (§9.1) | OpenGL 4.5 DSA; Vulkan; SDL_GPU | 3.3 is the highest version available everywhere, macOS included (it stops at 4.1). It covers every rendering technique in this design: MRT, sampleable depth, RGBA16F, texture arrays, 3D textures, instancing, UBOs, MAX blending. Staying inside the ES 3.0 subset keeps a web build possible. All GL code lives in one layer, so a future SDL_GPU backend for Metal, Vulkan or D3D12 stays possible (E4). |
| D4 | Projection | **Oblique 3/4:** `screen = (x, y − z)`. Isolated behind one module and one GLSL include. | 2:1 dimetric "diamond" isometric | "3/4 top-down" is the primary trait. Oblique keeps both floors and front-facing walls at 1:1 texel scale, which is how 3/4 pixel art is drawn. The "isometric-inspired" part, meaning volume, height and occlusion, comes from the 3D world model. Diamond isometric remains an extension (E2). |
| D5 | Visibility and sorting | **GPU depth buffer.** Depth is computed analytically for each surface from world geometry. Every quad is screen-aligned and texel-aligned. | CPU y-sort; topological sorting of sprites | Per-pixel correct occlusion between terrain, cliffs, props and characters, with no sorting bugs. Y-sort turns out to be a special case of the rule (§4.5). |
| D6 | Lighting | **Deferred, at framebuffer resolution.** A G-buffer, then lights drawn as screen quads into an RGBA16F light buffer. | Forward per-sprite lighting; baked light maps | The cost scales with screen area, not with sprite count, and lighting is naturally pixelated. World position is reconstructed from depth, so lights have true 3D height. |
| D7 | Entity–component system | **EnTT 4.0.** Components are plain structs, registered with `entt::meta` for reflection. | A custom sparse-set ECS | EnTT is the proven sparse-set ECS. Its meta system, event dispatcher, snapshot support and system organiser cover reflection, events, save games and scheduling without custom infrastructure. |
| D8 | Collision and physics | **Box2D 3.2** for everything in the xy plane. A thin engine layer adds height (z): ground height, gravity, step-up, ledges and height-aware contact filtering (§8). | A custom 2.5D kinematic solver; Box2D 2.4 | Box2D gives robust sliding, pushing, sensors, ray and shape casts, a character mover, snapshots and cross-platform determinism. Its pre-solve hook lets the engine enable or disable contacts every step based on height, so Box2D can serve a 2.5D world. |
| D9 | Content tools | **Tiled 1.12** (maps, JSON `.tmj`/`.tsj`) and **Aseprite** (sprites and animation, JSON + PNG export). Engine-owned runtime structures and importers. | LDtk; an in-engine map editor | These are the standard pixel-art tools. Importers isolate the engine from tool format changes. §13 defines the authoring conventions. |
| D10 | Editor and debugging | **Dear ImGui** (docking branch), built into development builds and toggled at runtime. Excluded from shipping builds. | A separate editor application | Inspecting and tuning the live game (lights, atmosphere, components) is where most iteration happens. Map editing stays in Tiled, with hot reload. ImGui is **not** used for in-game UI (§12). |
| D11 | Audio | **miniaudio** (`ma_engine`) | SDL3 audio; OpenAL Soft; FMOD | Single-file, permissive licence. Built in: mixing, sound groups as buses, spatialisation, streaming, filters and decoders. |
| D12 | Scripting | **Lua 5.4 + sol2**, optional behind a CMake option. Gameplay-level logic only. | No scripting; LuaJIT; Lua 5.5 | Fast iteration on quests, cutscenes and dialogue through coroutines and hot reload. Lua 5.4, because sol2 3.5.0 supports Lua 5.1–5.4 only (verified in its compatibility headers). Engine systems and hot loops stay in C++. |
| D13 | Build and dependencies | **CMake + Ninja** with `CMakePresets.json`. Dependencies are fetched with `FetchContent`, pinned to exact tags in a single file. | vcpkg; Conan; git submodules | A single `cmake --preset` builds on all three operating systems with nothing pre-installed except a compiler and CMake. `FETCHCONTENT_TRY_FIND_PACKAGE_MODE` still allows system or vcpkg packages when wanted. |
| D14 | Testing | **doctest** for unit tests. Golden-image render tests use a hidden SDL window, read back the low-resolution framebuffer, and run on Linux CI with Mesa's software OpenGL renderer (llvmpipe) under Xvfb. | GoogleTest; Catch2; no render tests | doctest compiles fast. Render tests are what keep a pixel-exact engine honest. §16 records the verification. |

---

## 3. The style contract (engine invariants)

These are enforced by code and covered by automated tests (§16).

1. **Texel integrity.** Every rendered art texel maps to exactly one framebuffer pixel. There is no scaling, no rotation and no sub-pixel placement. Only flips are allowed. Rotation, if ever needed, is pre-baked with a pixel-art rotation algorithm at load time (extension E7).
2. **One pixel grid.** World sprites, tiles, particles and game UI share one pixel size. Mixels (mixed pixel sizes) never appear.
3. **Neutral-light identity.** With ambient = 1, no other lights and post effects off, the output equals the source art bit for bit.
4. **Palette closure** (when palette mode is on). Every output pixel is a palette colour.
5. **Deterministic simulation.** A fixed timestep, seeded random number generators and stable iteration order mean the same build on the same platform produces the same frames from the same inputs. Box2D is deterministic across platforms. Engine simulation code is built without fast-math and uses its own trigonometry where results feed back into the simulation, so cross-platform determinism stays reachable.
6. **No per-frame heap allocation** in engine hot paths. Frame arenas, pools and pre-reserved vectors prevent frame-time spikes.

---

## 4. Space, projection and depth

This section is the mathematical core. Rendering, physics, lighting and shadows all derive from it. It does not depend on the language or the graphics API.

### 4.1 Units and axes

- **1 world unit = 1 art pixel.** Box2D is configured to the same unit with `b2SetLengthUnitsPerMeter(16)`, so physics needs no conversions (§8).
- **Axes:** +x = east (screen right), +y = south (toward the viewer, screen down), +z = up.
- **Tile size:** `T = 16` by default (configurable). Cell `(cx, cy)` covers `x ∈ [cx·T, (cx+1)·T)` and `y ∈ [cy·T, (cy+1)·T)`.
- **Elevation:** a level is `L = T` pixels tall by default (configurable), so a one-level cliff has a 16 px tall face.
- **Entity anchor:** an entity's position `(x, y, z)` is its **foot point**, where it touches the ground. A sprite's pivot is the foot point inside its image.

### 4.2 Oblique projection

```
sx = x − camX
sy = (y − z) − camY          (pixel row, 0 = top of the framebuffer)
```

All points on the line `(x, y + t, z + t)` land on the same pixel. That line is the view ray; larger `t` means closer to the camera. Two consequences:

- A **horizontal (flat) surface** at height z₀ maps 1:1: `Δsy = Δy`.
- A **vertical surface facing the camera (upright)** at y₀ maps 1:1: `Δsy = −Δz`.

Both are drawn at native texel scale. That is exactly how 3/4 pixel art is authored: floors and front faces are drawn flat, and side faces are folded into the top tiles by the artist. Surfaces facing ±x have zero screen width, and surfaces facing −y face away from the camera, so neither needs drawing.

### 4.3 Nearness and depth

The **nearness** of a world point is the distance along the view ray, up to a constant scale:

```
n = y + z          (larger = closer to the camera)
```

Combined with `sy = y − z`, this gives **`n = sy + 2z`**. Every planar surface therefore has nearness that is a linear function of screen position:

| Surface | Defined by | Nearness at screen row sy |
|---|---|---|
| Flat (floor, cliff top, rug, water) | height z₀ | `n = sy + 2·z₀` |
| Upright (character, wall, cliff face, tree) | base y₀ | `n = 2·y₀ − sy` |
| Any plane (ramps, stairs, slanted roofs) | plane equation | `n = a·sx + b·sy + c` |

**Each render quad carries a nearness plane `(a, b, c)`.** The vertex shader evaluates it at the quad's corners, and linear interpolation makes it exact at every pixel. A sprite can optionally supply a per-texel offset map for volumetric props (§4.6); only that shader variant writes `gl_FragDepth`.

**Depth buffer mapping** (24-bit depth texture, depth test `GL_LEQUAL`):

```
nMin = camY + 2·zMin − pad
nMax = camY + H + 2·zMax + pad
D    = (nMax − n) / (nMax − nMin)          (nearer → smaller D)
```

`zMin` and `zMax` are the world's height bounds. Over a range of a few thousand units, 24 bits resolve about 1/4000 px, so z-fighting comes only from exact ties, which §4.7 handles.

### 4.4 Reconstructing the world position of any pixel

From pixel `(col, row)` (row 0 at the top; the shader flips `gl_FragCoord.y`) and its depth `D`:

```
n  = nMax − D·(nMax − nMin)
sy = camY + row + 0.5
z  = (n − sy) / 2
y  = sy + z
x  = camX + col + 0.5
```

The G-buffer therefore needs **no position target**. Lights, shadows, fog and cloud shadows all get exact 3D positions from the depth texture.

### 4.5 Why one rule replaces all sorting (proof sketch)

- **Upright vs upright** (two characters): `n_a − n_b = 2(y₀a − y₀b)` on every overlapping row. This is exactly y-sorting, so y-sort is a special case.
- **Upright standing on a flat surface:** the upright wins where `sy < y₀ − z₀ = sb` (its base row). All its pixels are at or above `sb`, so it is never cut by the floor it stands on. At the foot row the two tie; see §4.7.
- **Upright behind a raised platform** (character on low ground, platform between it and the camera): the platform top at height `z₀ > z_base` beats the character on rows `sy ≥ y₀ − z₀`. The character's lower body is hidden and its upper body shows, which is physically correct. A platform *behind* the character never wins.

**Worked example** (T = 16; camera at the origin). The upper level covers `y ∈ [0, 32)` at `z = 16`. The cliff face stands at `y = 32`. Ground at `z = 0` lies below.

| Thing | Nearness |
|---|---|
| Cliff top (flat, z₀ = 16) | `sy + 32` |
| Cliff face (upright, y₀ = 32) | `64 − sy` |
| Ground (flat, z₀ = 0) | `sy` |
| Hero on the ground at y₀ = 40 | `80 − sy` |

At row 20, the hero (60) beats the cliff face (44), so the hero is drawn in front of it.

Now put the hero on the upper level at `(y₀, z₀) = (20, 16)`. Its nearness is `40 − sy`, and at row 0 it beats the cliff top (`40 > 32`).

Finally, put a pillar at `y₀ = 50` and the hero just behind it at `y₀ = 45`. The pillar's nearness `100 − sy` beats the hero's `90 − sy`, so the hero is occluded.

These cases become golden render tests in milestone M2.

### 4.6 Where billboards are wrong, and the tools to fix it

An upright billboard treats a volumetric object as a flat card at its base line. That is fine for characters, trees and most props. The cases where it fails each have a dedicated fix:

| Case | Tool |
|---|---|
| Wide, deep objects (tables, carts, market stalls) | **Block props:** one image split into a flat top quad and an upright front quad, each with its own nearness plane, given a footprint `(w, d, h)`. |
| Irregular volumes (a boulder, a building with an overhanging roof) | **Depth-offset map:** the normal map's alpha channel stores a signed per-texel offset Δ in world y. The shader adds `2Δ` to n and Δ to z. |
| Effects that must read on top (a sword swing over a ledge, hit sparks) | **`depthBias`** per sprite, or the `overlay` layer, which uses depth test but no depth write and draws after opaques. |
| Player hidden behind canopies or roofs | **Occlusion reveal:** pixels of sprites flagged `revealable` that are nearer than the focus entity, inside a radius around it, are dithered out (screen-door transparency). This keeps the G-buffer alpha binary. |

### 4.7 Ties, snapping and the camera

- **Simulation** runs in floating point. **Extraction** interpolates between the previous and current fixed-step states, then snaps: `sx = round(x)` and `sy = round(y − z)`. The quantity `y − z` is rounded as one value, never y and z separately, to avoid double-rounding mismatch. Nearness planes use the *snapped* base row, so depth agrees with the pixels.
- **Foot ties:** uprights get a bias of `ε = 0.5` nearness units, so feet never z-fight the floor. Equal-nearness uprights draw in stable entity order, which keeps the output deterministic.
- **Camera modes:**
  - `pixel` (default): the camera snaps to whole framebuffer pixels. The scene is crisp and authentic. Scrolling moves in whole pixels, which is fine at 60 Hz with 3× or larger scaling.
  - `smooth`: renders a (W+2)×(H+2) framebuffer at `floor(cam)` and applies `frac(cam)` as an offset in the upscale pass. The world scrolls smoothly, but the followed sprite can wobble by up to half an art pixel relative to the screen. The trade-off is documented, not hidden.
- **Dither patterns are anchored to the world grid** (pixel + floor(cam)), so they never crawl when the camera scrolls.

---

## 5. Technology stack

### 5.1 Libraries, versions and roles

Versions are the latest stable tags as of 2026-12-14. They are pinned in `cmake/Dependencies.cmake` and upgraded deliberately, never implicitly.

| Library | Pinned version | Role in ObskurEngine | Deliberately *not* used for |
|---|---|---|---|
| **SDL3** | `release-3.4.22` | Window, GL context, events, keyboard, mouse, gamepads (with mapping DB), high-DPI, timing, base and preference paths, file dialogs (editor), main-loop callbacks | Audio (miniaudio does it); 2D rendering (`SDL_Renderer`); SDL_GPU (possible future backend, E4) |
| **OpenGL 3.3 core** via **glad** | glad `v2.0.8` generator; loader generated for exactly GL 3.3 core plus optional `KHR_debug` | All rendering | Anything above 3.3 or outside the ES 3.0 subset (§9.1). Because the loader only knows 3.3 functions, newer ones cannot sneak in. |
| **GLSL** | `#version 330 core` (a preamble swaps in `300 es` for a future web build) | All shaders. A small engine preprocessor adds `#include` and variant `#define`s. Shaders hot-reload in development. | — |
| **GLM** | `1.0.3` | Vectors, matrices, `ivec` rectangles, packing helpers | Simulation-critical trigonometry (deterministic engine versions instead) |
| **EnTT** | `v4.0.0` (requires C++20) | Registry, views and groups; `entt::meta` reflection; `entt::dispatcher` events; snapshots for save games; signals for component lifecycle (for example Box2D body creation) | Resource management (the engine's asset manager owns that) |
| **Box2D** | `v3.2.0` (C API) | xy collision and dynamics, sensors, ray, shape and mover casts, debug draw, snapshots | Vertical (z) motion, which the engine's height layer handles (§8) |
| **Tiled** | `1.12.x` (editor), JSON map format | Map authoring: height, terrain and decoration layers, objects, zones, lights, per-tile collision, tile animation. An engine-generated Tiled project supplies custom property types. | Runtime: the engine reads `.tmj`/`.tsj` and has no Tiled dependency |
| **Aseprite** | 1.3+ (editor), JSON + PNG export | Sprites, animation tags, slices (pivots, hitboxes), material layers (§13.2) | Runtime: reads only exported JSON + PNG, so CI never needs Aseprite installed |
| **Dear ImGui** | `v1.93.1-docking`, SDL3 + OpenGL3 backends | Editor panels, inspector, debug overlay, console | In-game UI |
| **miniaudio** | `0.11.26` | Mixer, buses, spatial audio, music streaming, filters, decoders (WAV, FLAC, MP3; OGG through `stb_vorbis`) | — |
| **Lua + sol2** | Lua `v5.4.9`, sol2 `v3.5.0` | Optional gameplay scripting: triggers, quests, cutscenes, dialogue | Engine systems, per-entity hot loops |
| **stb** (`stb_image`, `stb_image_write`, `stb_rect_pack`, `stb_vorbis`) | pinned commit | PNG load and save (assets, golden tests, screenshots), skyline atlas packing, OGG decoding | — |
| **nlohmann/json** | `v3.12.0` | Tiled, Aseprite, prefab, config and save-file JSON | Per-frame data |
| **doctest** | `v2.5.3` | Unit and render-test runners | — |
| **Tracy** (optional) | `v0.15.0` | CPU and GPU frame profiling in development builds | Shipping builds |

### 5.2 Containment rule

Each third-party library may be included **only inside its owning module**. CMake target boundaries enforce this (§6.3):

| Library | Allowed in |
|---|---|
| SDL3 | `platform/`, `editor/` (ImGui backend), `app/` |
| OpenGL / glad | `gfx/`, `render/`, `editor/` (ImGui backend) |
| Box2D | `physics/` |
| miniaudio | `audio/` |
| Lua, sol2 | `script/` |
| Dear ImGui | `editor/`. Other modules expose debug data through plain structs that the editor draws. |
| nlohmann/json | `assets/` importers, `scene/` serialisation |
| EnTT, GLM | Everywhere above `core/`. They are the engine's vocabulary types. |

Swapping a library therefore touches one module. Examples: an SDL_GPU backend touches only `gfx`/`render`, and FMOD instead of miniaudio touches only `audio`.

---

## 6. System overview

### 6.1 Layers

```
┌───────────────────────────────────────────────────────────────────────────────┐
│ GAME            C++ scenes, systems, components, prefabs · optional Lua scripts│
├───────────────────────────────────────────────────────────────────────────────┤
│ app             SDL main callbacks · Engine facade · config · loop wiring      │
├──────────────┬──────────────┬──────────────┬──────────────┬───────────────────┤
│ editor (dev) │ script (opt) │ audio        │ render       │                   │
│ Dear ImGui   │ Lua + sol2   │ miniaudio    │ passes, light│                   │
│              │              │              │ colour, UI   │                   │
│              │              │              ├──────────────┤                   │
│              │              │              │ gfx (GL 3.3) │ platform (SDL3)   │
├──────────────┴──────────────┴──────────────┴──────────────┴───────────────────┤
│ sim             scene · world/tilemap · physics (Box2D + z) · anim · particles │
│                 fx state · camera · environment · input actions · assets(CPU)  │
├───────────────────────────────────────────────────────────────────────────────┤
│ core            math (GLM + nearness, OKLab, deterministic trig) · log · rng   │
│                 time · arenas/pools · events · jobs · file I/O abstraction     │
└───────────────────────────────────────────────────────────────────────────────┘
```

### 6.2 Dependency rules

1. Dependencies point **down only**. `core` depends only on GLM and the standard library.
2. **`sim` has no GL, no SDL video and no audio.** It builds and tests headless, which makes deterministic replays and physics tests possible in plain CI.
3. **Rendering reads simulation only through extraction** (§9.2). The renderer never iterates the registry while drawing.
4. `gfx` is mechanism: RAII GL objects, a state cache, shader programs, render targets. It knows nothing about sprites, tiles or lights. `render` holds the policy.
5. `audio`, `script` and `editor` are leaves. Nothing in `sim` or `render` depends on them.
6. Game code uses the public headers under `include/obskur/`. Internals stay reachable but carry no stability promise.

### 6.3 CMake targets

| Target | Kind | Contains | Links |
|---|---|---|---|
| `obskur_core` | static | `core/` | glm |
| `obskur_sim` | static | `sim/` (`scene`, `world`, `physics`, `anim`, `particles`, `fx`, `input`), CPU-side `assets` (decode, import) | core, EnTT, Box2D, nlohmann_json, stb |
| `obskur_platform` | static | `platform/` | core, SDL3 |
| `obskur_render` | static | `gfx/`, `render/`, game UI drawing | core, sim (read-only headers), glad |
| `obskur_audio` | static | `audio/` | core, sim, miniaudio |
| `obskur_script` | static, `OBSKUR_SCRIPTING` | `script/` | core, sim, lua, sol2 |
| `obskur_editor` | static, `OBSKUR_EDITOR` | `editor/` | everything above, imgui |
| `obskur` | interface/facade | `app/`, the engine loop | all enabled targets |
| `sandbox`, `demo_mN` | executables | demos per milestone | obskur |
| `obskur_tests`, `obskur_render_tests` | executables | doctest suites | sim / obskur |
| `obskur_cook`, `obskur_devart` | executables (tools) | asset helpers, placeholder-art generator | core, sim |

### 6.4 Module responsibilities

| Module | Owns |
|---|---|
| `core` | Nearness and projection maths, OKLab, deterministic trig, seeded random numbers, logging (`std::format`), assertions, frame arenas and pools, small job system (`std::jthread`), virtual file system (dev folder or packed archive) |
| `platform` | Window and GL context, high-DPI pixel size, event pump, input devices, paths (`SDL_GetBasePath`, `SDL_GetPrefPath`), clipboard, file dialogs |
| `gfx` | RAII GL handles, state cache, shader preprocessor and hot reload, textures, texture arrays, 3D textures, render targets (MRT), buffers and VAOs, instanced draws, GPU timer queries, debug labels |
| `render` | Projection uniforms, camera, extraction into a render list, sprite and chunk batching, the pass pipeline, lighting, shadows, colour pipeline, upscale, game UI drawing, debug buffer views |
| `sim/assets` | Asset handles, reference counts, load groups, async decode on worker threads, placeholders, hot-reload file watching (mtime polling in development builds), Aseprite and Tiled importers |
| `sim/world` | Tile map, terrain height grid, chunks, cliff and ramp generation, zones |
| `sim/physics` | Box2D world ownership, EnTT ↔ Box2D sync, height layer, ground queries, triggers |
| `sim/anim` | Sprite animation clips, directional sets, frame events, tweens |
| `sim/particles` | CPU emitters and simulation |
| `sim/fx` | Weather, wind field, time of day, palette-cycle clocks, reveal focus |
| `sim/scene` | Scene lifecycle, scene stack, transitions, prefabs, environment, serialisation |
| `audio` | Buses, spatial sources, music crossfade, ambience zones, reverb |
| `script` | Lua state, sol2 bindings, script components, coroutine scheduler, hot reload |
| `editor` | ImGui docking layout and panels (§15) |

---

## 7. Runtime model

### 7.1 Entry point and frame lifecycle

The engine implements SDL3's main callbacks (`SDL_MAIN_USE_CALLBACKS`): `SDL_AppInit`, `SDL_AppEvent`, `SDL_AppIterate` and `SDL_AppQuit`. A game provides one function, `obskur::AppDesc obskurMain(std::span<char*> args)`, which returns its configuration and first scene.

```
SDL_AppIterate()
 └─ Loop::tick(realDt = clamp(now − last, 0, 250 ms))
     ├─ acc += realDt · timeScale
     ├─ while acc ≥ dt (dt = 1/60 s):
     │     input.latch()                       ← pressed/released edges latched per step
     │     scheduler.runFixed(scene)           ← phases in §7.3 (incl. b2World_Step)
     │     dispatcher.update()                 ← deliver queued events
     │     acc −= dt
     ├─ alpha = acc / dt
     ├─ renderer.render(scene, alpha)          ← extract → passes (§9.5)
     ├─ editor.frame()                         ← dev builds only
     └─ SDL_GL_SwapWindow                      ← vsync paces the loop
```

`Engine::step(n)` advances exactly n fixed steps and renders once. Tests and replays use it.

**Threads:**
- The main thread runs SDL events, simulation, extraction and all GL calls.
- A worker pool decodes images and parses JSON for asset loading. GL uploads happen back on the main thread.
- Box2D can use the same pool through its task callbacks. Physics starts single-threaded and switches on once profiling justifies it.
- miniaudio runs its own audio thread. The game talks to it through lock-free command queues.

### 7.2 ECS conventions (EnTT)

- **Components are plain aggregate structs** with no behaviour. Each is registered once through a helper macro, for example `OBSKUR_COMPONENT(Transform, x, y, z)`. The macro registers the type and its fields with `entt::meta`. That single registration drives:
  1. JSON serialisation (prefabs, save games, editor presets);
  2. the ImGui inspector;
  3. applying Tiled custom properties to spawned entities;
  4. the Tiled project's custom-type export, so editor fields match engine components;
  5. Lua access to component fields.
- **Systems are free functions** `void(SystemContext&)`, registered into phases. `SystemContext` exposes the registry, fixed dt, input, events, physics, assets and random numbers.
- **Structural changes during iteration:** destruction is deferred through a `PendingDestroy` tag, which a cleanup system processes at the end of each phase. Adding components of the iterated types is avoided inside views.
- **Lifecycle signals** (`on_construct` / `on_destroy`) create and destroy external resources such as Box2D bodies, audio voices and script instances.
- **Hierarchy:** an `Attach { parent, offset }` component covers held items and lamps on carts. There is no general scene graph.

**Core components:** `Transform{x,y,z}` (plus a hidden previous copy for interpolation) · `Sprite` · `Animator` · `Body` · `Trigger` · `Light` · `Occluder` · `ShadowCaster` · `Emitter` · `AudioSource` · `Facing` · `Attach` · `Name` · `Script` · tag components.

### 7.3 Scheduler phases (fixed step, in order)

`input → script → gameplay → physics → postPhysics → animation → fx → camera → audio`

Within a phase, systems run in registration order. `entt::organizer` can later derive a parallel schedule from declared read and write sets, once profiling justifies parallelism. Extraction runs once per displayed frame, not per step.

### 7.4 Events

Events go through `entt::dispatcher`. Producers call `enqueue`, and the loop calls `update()` at the end of each phase, delivering in emission order. This keeps delivery deterministic and reentrancy safe. Main sources:
- physics: contacts, trigger enter and exit, landed;
- animation: frame events such as `footstep`;
- scenes: enter and exit;
- assets: reloaded.

### 7.5 Scenes, prefabs, environment

- **`Scene`** owns an `entt::registry`, a `TileMap`, a Box2D world, a `Camera`, an `Environment` and its systems. Lifecycle: `load()` (asynchronous asset group) → `enter()` → (`pause` / `resume`) → `exit()`.
- **`SceneStack`** holds overlay scenes such as pause menus or dialogue above a frozen world. Transitions include fade and a pixel dither-dissolve that uses the Bayer pattern.
- **Prefabs** are JSON component bundles, applied through meta reflection, with optional C++ factory hooks. Tiled objects reference prefabs by class name.
- **`Environment`** holds per-scene atmosphere: time of day, sun, ambient sky and ground colours, fog, wind, weather, grading LUTs and palette. Zones (§10.5) can override and blend it.
- **Save games** combine an EnTT snapshot (meta-serialised components), a Box2D world snapshot (`b2World` snapshot API, Box2D 3.2), and the scene and map ids.

### 7.6 Input

SDL3 devices (keyboard, mouse, `SDL_Gamepad`) feed an **action map**: named buttons (`jump`, `interact`) and 2D axes (`move`) with rebindable sources, dead zones and repeat. Bindings are stored as JSON in the preference path. Edges are latched per fixed step, so a tap between steps is never lost. Mouse-to-world picking walks the CPU-side render list (§9.12), with no GPU readback stall.

---

## 8. Physics: Box2D for xy, an engine layer for height

Box2D simulates a flat 2D world. ObskurEngine has heights. The design keeps Box2D in charge of everything it does well (contacts, sliding, pushing, sensors, casts) and adds z on top.

### 8.1 Bodies and units

- `b2SetLengthUnitsPerMeter(16)` is called once at start-up, so Box2D works in pixels with its tolerances scaled correctly. World gravity is `(0, 0)`, because gravity acts on z, which Box2D never sees.
- **Engine `Body` component:** a Box2D body id; a footprint shape (circle, capsule, box or polygon in xy, anchored at the foot point); `z`, `vz`, `height`, `stepUp`; a ledge policy; `onGround` and `groundZ`.
- Characters are dynamic bodies with rotation locked and velocity set each step from gameplay. They slide along walls and push crates naturally. If player feel needs it, Box2D's mover API (`b2World_CollideMover` + `b2SolvePlanes`) is the kinematic alternative.
- **Static geometry:**
  - Terrain walls are chain shapes generated per chunk from height contours.
  - Object colliders come from Tiled per-tile and per-object collision shapes.
  - Every static shape carries a vertical span `[zBottom, zTop)` in a side table keyed by shape id.

### 8.2 Height-aware contacts (the key mechanism)

Shapes on z-aware bodies enable pre-solve events. The world's `b2PreSolveCallbackFcn` runs **every step for every touching contact** of awake dynamic bodies. It sets `manifold->pointCount = 0` to disable a contact (verified in the Box2D 3.2 headers). The rule, for a body at `z` with `height` and `stepUp` against a span `[zb, zt)`:

```
blocks = (zt > z + stepUp) && (zb < z + height)                    // solid in the body's vertical extent
       || (isLedge && ledgePolicy == Block && z >= zt − stepUp)     // standing on top, edge guarded
```

| Situation | Result |
|---|---|
| Walking into a 16 px cliff from below (stepUp 4) | Blocked |
| Walking up a 4 px step | Passes; the vertical solver snaps up |
| Jumping high enough at a ledge | Passes; lands on the upper level |
| Walking under a bridge deck | Passes; `zb` is above the head |
| Walking off a cliff edge from above | `fall` policy drops the body; `block` policy holds it at the edge |
| Two characters on different levels | Never collide |

The callback is thread-safe by construction: it only reads z data that is written between steps.

### 8.3 Vertical solver (engine, after `b2World_Step`)

1. **Ground query:** `groundZ = max(terrain surface at the foot point, tops of walkable static shapes under the footprint)`, considering only surfaces at or below `z + stepUp`. Terrain comes from the floor grids with ramp interpolation. Walkable tops come from a Box2D overlap query with a "walkable" category.
2. **Integrate:** `vz −= g·dt; z += vz·dt`. Land when `z ≤ groundZ`. Step-down snapping keeps bodies on ramps and stairs.
3. **Sync:** Box2D body move events write `Transform.x/y`. The solver writes `Transform.z`.

### 8.4 Triggers and queries

- **Triggers:** Box2D sensor events give 2D overlaps. The engine keeps the overlap pairs and checks the z-span overlap every step, emitting 3D `TriggerEnter` and `TriggerExit` events. A character jumping over a pressure plate therefore does not trigger it.
- **Queries for gameplay and AI:** ray casts, shape casts and overlap queries go through Box2D, with z filtering applied in the result callbacks.
- **Shadows read physics:** an entity's blob shadow sits at `groundZ`. Jumping off a cliff shows the shadow on the ground far below, which is the strongest depth cue the 3/4 view has.

---

## 9. Rendering

### 9.1 Portable GL subset

The renderer uses only features that exist in both **OpenGL 3.3 core** and **OpenGL ES 3.0 / WebGL2** (with `EXT_color_buffer_float`). That keeps a web or mobile port mechanical.

| Excluded | Why it doesn't matter here |
|---|---|
| Geometry shaders, texture buffers, `CLAMP_TO_BORDER`, `layout(binding=…)` | Not needed: instancing, UBOs and texture-unit uniforms cover every case |
| `glPolygonMode` (wireframe), `KHR_debug` | Development-only, behind `#ifdef` and runtime checks. On macOS (GL 4.1, no debug output) they are simply skipped. |
| Base-vertex draw variants | Chunk buffers use instancing instead |

### 9.2 Extraction and the render list

Once per displayed frame, `extract(scene, alpha)` produces a flat **RenderList** in frame-arena memory. It is the only bridge between simulation and rendering.

| Bucket | Contents | Order |
|---|---|---|
| `opaque` | Sprites, block props, opaque particles (binary alpha) | By pipeline, then texture page, then stable id. Depth resolves visibility. |
| `chunks` | References to visible static chunk buffers | Any order |
| `decals` | Blob and contact-shadow decals, silhouette shadows | Any order (multiplicative) |
| `occluders` | Footprint spans for the shadow heightfield | Any order |
| `lights` | Point and spot lights culled to the screen, plus the sun | — |
| `translucent` | Smoke, glows, glass, water spray, light shafts | Far to near by nearness, then id |
| `reflective` | Sprites mirrored into water | Any order |
| `ui` | Game UI sprites and text | Painter's order |

Extraction does the interpolation, snapping (§4.7), culling and animation-frame lookup. It writes into persistent, grow-only instance buffers, so nothing is allocated per frame.

### 9.3 The universal quad

Everything world-side is drawn as one instanced primitive: a **screen-aligned, texel-aligned rectangle with a nearness plane**.

```
struct QuadInstance {          // ≈ 48 bytes, tightly packed, one VBO with divisor 1
  int16_t  rect[4];            // screen x, y, w, h: integer pixels, camera-relative
  uint16_t uv[4];              // atlas texel x, y, w, h (+ flip bits)
  uint16_t page, animFrames;   // texture-array layer; tile animation frame count
  float    plane[3];           // a, b, c: n(sx, sy) = a·sx + b·sy + c
  uint32_t tint;               // RGBA8 multiplicative tint (0xFFFFFFFF = identity)
  uint32_t flags;              // surface kind · material id · normal/emissive/offset maps ·
                               // sway · reveal · palette-cycle table · shadow mode
  uint16_t animMs, pad;        // tile animation frame duration
};
```

`rect` is integer-valued (`glVertexAttribIPointer`), so every texel lands exactly on a pixel. The vertex shader cannot break texel integrity because it never scales the rectangle.

### 9.4 Textures and materials

- **Atlas pages** are `2048×2048` layers of a `GL_TEXTURE_2D_ARRAY`. All sprites and tiles share a few array textures, so a whole frame takes about 10–20 draw calls.
- **Parallel material arrays** use an identical layout and the same UVs: albedo `RGBA8` · normal + depth-offset `RGBA8` · emissive + specular `RGBA8`.
- A sprite without a normal map uses analytic defaults: upright faces point `(0, 0.6, 0.8)` in world space, which reads well on characters, and flats point `(0, 0, 1)`. This is configurable per sprite.
- **Packing** uses `stb_rect_pack` (skyline), uploads with `glTexSubImage3D`, and pads each region with a 1 px extrusion. Hot-reloaded images are re-packed into the same region when they fit.
- **Sampling** is always `GL_NEAREST`, without mipmaps.

### 9.5 Pipeline

All passes run at framebuffer resolution (W×H, default 640×360) unless noted.

```
 ┌─ Heightfield (world-space, top-down, around camera) ← occluders, static chunk heights
 │
 ├─ 1  G-buffer        opaque quads + chunks + reflective mask   → A, N, E, Depth
 ├─ 2  Decals          blob / contact / silhouette shadows       → S  (multiply)
 ├─ 3  Lighting        hemisphere + sun (cloud shadows, heightfield shadows)
 │                     + point/spot light quads (additive)       → L  (RGBA16F)
 ├─ 4  Composite       A × band(L) × S + E                       → C  (RGBA16F)
 ├─ 5  Reflections     mirrored sprites composited on water mask → C
 ├─ 6  Translucent     forward, per-instance lighting, depth-tested, no depth write → C
 ├─ 7  Atmosphere      height fog · light shafts                 → C
 ├─ 8  Bloom           threshold → ½ → ¼ → ⅛ → upsample-add      → C
 ├─ 9  Grade           3D LUT (blend of two by time of day / zone) → C
 ├─10  Palette         nearest-palette 3D LUT + world-anchored Bayer dither → C8
 ├─11  Upscale         integer scale · letterbox or expand · smooth-camera offset → window
 ├─12  UI              low-res UI target, upscaled with the same integer factor   → window
 └─13  Editor/Debug    Dear ImGui at native resolution (dev builds)                → window
```

The pipeline is a **list of pass objects with named inputs and outputs** (a minimal render graph). Games can insert, replace or disable passes, for example adding a heat-haze distortion before pass 7. Disabled features cost nothing. In the editor, passes 11–12 can target an offscreen texture shown in an ImGui viewport.

### 9.6 G-buffer layout

| Target | Format | Contents |
|---|---|---|
| A | RGBA8 | albedo.rgb · a = material id (default, unlit, water, foliage, metal, …) |
| N | RGBA8 | world-space normal (encoded) · a = specular strength |
| E | RGBA8 | emissive.rgb · a = flags (receives shadows, receives AO) |
| Depth | `GL_DEPTH_COMPONENT24` texture | normalised nearness. World position is reconstructed from it (§4.4). |

Alpha is **binary**: texels with alpha < 0.5 are discarded, so the depth buffer stays exact. Real translucency goes to pass 6.

**Tangent-to-world normals:** for upright surfaces, screen right → +x, screen up → +z, toward viewer → +y. For flat surfaces, screen right → +x, screen up → −y, toward viewer → +z. Sloped planes derive their basis from the nearness plane.

### 9.7 Lighting

- **Hemisphere ambient:** `mix(groundColour, skyColour, N.z·0.5 + 0.5)`. Cool ambient against warm key light produces the painterly hue shift for free.
- **Sun or moon:** azimuth and elevation come from time of day. The term is `wrap(N·L)` (half-Lambert-style wrap is configurable) × cloud shadow × heightfield shadow.
- **Point and spot lights:** world `(x, y, z)` with radius, colour, intensity, windowed smooth falloff, optional flicker curve, optional shadows. Each light is drawn as a screen quad. A sphere of radius r projects to `[sx ± r] × [sy ± 2r]`, because the y and z extents add up on screen. Blending is additive into `L`. Per-light parameters live in a UBO.
- **Emissive** pixels skip lighting and feed bloom.
- **Light banding** (painterly mode): the light intensity `I` is quantised to `N` bands with a world-anchored Bayer offset, `L′ = L · q(I + bayer·Δ)/I`. Quantising intensity rather than each channel avoids hue breaks. With `N = 0`, banding is off.
- **Specular:** a small Blinn term from the specular channel, also banded. It gives wet stone and metal their glints.
- **Light budget:** up to 128 visible lights. The sun and ambient are full-screen. Point-light cost is proportional to the light's screen area.

### 9.8 Shadows and grounding

These tiers can be combined per entity and per light:

| Tier | Technique | Used for |
|---|---|---|
| Contact / blob AO | A flat ellipse decal at `groundZ`, depth-tested, multiplied into S. The entity itself is nearer, so its own feet stay unshadowed. | Every character and prop. This is the grounding that 3/4 art depends on. |
| Silhouette | The sprite's alpha sheared onto the ground plane along the sun direction: an upright pixel at height h moves by `−h·(Lx, Ly)/Lz`. Drawn nearest-sampled into S. | Characters in sunlight (stylised, readable) |
| Heightfield | A world-space top-down `RG16F` map around the camera. R = maximum occluder top; G = 1 − minimum occluder bottom, so a single `GL_MAX` blend tracks both. Shading ray-marches 16–32 steps from the pixel's reconstructed 3D position toward the sun or light. The ray is blocked where `zMin ≤ rayZ ≤ zMax`. The start is jittered with Bayer, which gives **dithered penumbrae**. | Terrain, cliffs, trees and buildings for the sun and selected lights |

The heightfield is fed by chunk heights (re-rasterised only on change) and occluder footprints (trunk columns, canopy discs with a z-span) stamped each frame. Its limit is one z-span per texel, so overhangs are approximated (§21).

### 9.9 Translucency

Translucent instances are rendered **forward** after compositing. They are depth-tested against the G-buffer depth without writing depth, and sorted far to near. Lighting is evaluated **per instance** in the vertex shader from the same light UBO: ambient, sun and the nearest k lights. Smoke near a torch glows orange, and no deferred translucency machinery is needed.

### 9.10 Atmosphere

- **Height fog:** low-lying mist with density as a function of `(zFog − z)` from the reconstructed height, coloured by the environment. A cheap noise scroll gives drift.
- **Cloud shadows:** a tiling noise texture is sampled where the sun ray through the pixel hits the cloud layer, `P.xy + (zCloud − P.z)·L.xy/L.z`, and scrolled by the wind. It runs inside the sun term.
- **Light shafts:** authored shaft entities, which are translucent gradient quads with dithered alpha and animated noise, flagged so they fade with the sun. Screen-space god rays are extension E6.
- **Backdrop layers:** parallax screen-space layers drawn at maximum depth, such as sky or a void below floating islands.
- **Weather:** rain, snow, fog banks and falling leaves via particles, plus surface response. Wetness darkens albedo and raises specular, and puddles reflect, through the water material.

### 9.11 Colour pipeline

- **Authoring space:** sRGB texels uploaded as `GL_RGBA8` (not `GL_SRGB8_ALPHA8`). Lighting runs in linear space (exact piecewise sRGB decode in the shader, encode at composite). At neutral light the round trip through `RGBA16F` is exact, which preserves invariant 3. A golden test enforces it.
- **Grading:** 32³ 3D LUTs (`GL_TEXTURE_3D`), authored as standard `1024×32` PNG strips. Two LUTs blend by the time-of-day or zone weight.
- **Palette mode:** a 64³ nearest-colour LUT in **OKLab** (perceptual), built on the GPU when a palette loads (≤256 colours; `.hex` or `.gpl`). It renders slice by slice into the 3D texture via `glFramebufferTextureLayer`. An ordered Bayer offset, anchored to the world, is applied before the lookup, so gradients produced by lighting become hand-dithered-looking pixel ramps. This makes invariant 4 hold.
- **Palette cycling:** a sprite flags a cycle table. Up to 16 key colours per table are matched exactly and replaced by time-animated sequences. Used for water, lava and waterfalls.
- **Palette swaps:** key-colour remapping per entity, for team colours and damage flashes.

### 9.12 Output, picking and debug views

- **Scale modes:**
  - `integer-letterbox` (exact);
  - `integer-expand` (default): keep the integer scale and grow W×H to fill the window, so a larger window shows more world;
  - `fit`: non-integer, with a sharp-bilinear shader as the least-bad fallback.
  
  Scale is computed from `SDL_GetWindowSizeInPixels`, so high-DPI displays get true device pixels.
- **The game UI** is a separate W×H target upscaled by the same integer factor. It never receives the smooth-camera offset and stays pixel-locked to the screen.
- **Picking** runs on the CPU. The render list is walked nearest-first, testing the rectangle and the texel alpha from a per-page CPU alpha bitmask. There is no GPU readback stall.
- **Debug buffer views** (editor): albedo · normals · nearness · reconstructed height · light · shadow mask · heightfield · overdraw. Per-pass GPU timings come from `GL_TIME_ELAPSED` queries.

---

## 10. World

### 10.1 Runtime map model

```
TileMap
 ├─ meta: tileSize, levelHeight, width, height (cells), chunkSize (32)
 ├─ floors[]                       ← usually one; more for bridges and multi-storey (§10.6)
 │    ├─ height:  vector<uint8_t>  ← elevation level per cell (255 = hole)
 │    ├─ shape:   vector<uint8_t>  ← full | ramp-N/E/S/W | stairs-N/S | half-step
 │    └─ terrain: vector<uint8_t>  ← terrain type per cell (grass, dirt, stone, water…)
 ├─ tileLayers[]                   ← visual tiles: grid + surface (flat on top, or upright) + floor
 ├─ objects[]                      ← prefab instances {prefab, x, y, z, properties}
 ├─ colliders[]                    ← extra collision polygons with z-spans
 └─ zones[]                        ← polygons with environment and audio overrides
```

The height grid is the **single source of truth** for rendering, physics and the shadow heightfield. Cliff faces and terrain collision walls are generated from height differences, so collision and visuals cannot disagree.

### 10.2 Terrain to geometry

For each cell at level `h` (with `z = h·L`):

1. **Top surface:** the cell's visual tiles are drawn as flat quads at height z.
2. **Cliff face:** if the south neighbour is lower (level `h′ < h`), an upright quad at `y = (cy+1)·T` spanning `z ∈ [h′·L, h·L)`. It uses cliff tiles chosen by left, middle and right edge rules from the east and west neighbours, unless the artist painted the face manually (§13.1).
3. **Ramps and stairs:** planar quads with general nearness planes (§4.3) and their own art.
4. **Hidden edges:** north, east and west edges produce no geometry. Edge outlines are part of the top tiles, as 3/4 artists draw them.

### 10.3 Terrain painting and autotiling

Visual terrain transitions (grass to dirt and so on) are painted in **Tiled with Wang sets**, so the artist sees the final result while painting. The engine only autotiles what Tiled cannot know about: **cliff faces** derived from the height layer. Those rules are data (a cliff tileset with properties), not code.

### 10.4 Chunks

The map is split into 32×32-cell chunks. Each chunk owns **static instance buffers** (tops, faces, decorations), built once and rebuilt only when the map is edited or hot-reloaded. Animated tiles, taken from Tiled tile animations, animate in the shader from time and per-instance frame data, so no CPU rebuild is needed. Chunks outside the camera window (plus a margin) are culled. Streaming chunks for very large worlds is extension E8.

### 10.5 Zones

Zones are polygons carrying overrides: ambient colours, fog, LUT, music, ambience, reverb and weather. Overlapping zones blend by priority with a fade distance, so walking into a cave gradually changes light, sound and grading.

### 10.6 Multiple floors

Bridges, balconies and multi-storey ruins are stacked `floors[]`. Each floor's cells can be holes. Physics picks the highest floor surface at or below `body.z + stepUp`. Rendering needs nothing special, because depth already handles a bridge over a river correctly.

---

## 11. Animation, particles, effects, audio

- **Sprite animation:** clips with per-frame durations, plus ping-pong, loop and once modes. **Directional sets** cover 4 or 8 directions with mirror rules (for example, west = east flipped). **Frame events** (`footstep`, `hitbox:on`) and **slices** (pivot, hitboxes, attach points) come from Aseprite.
- **Tweens:** property tweens on component fields through meta, with pixel-art-friendly easing. Snapping happens at extraction, so tweens stay smooth in simulation.
- **Particles:** CPU-simulated in struct-of-arrays pools (10k+). Each particle has a 3D position with gravity, drag, wind response and ground collision against `groundZ`. Particles are either single pixels or sprite frames, opaque (G-buffer, lit) or translucent (forward), and keep texel integrity.
- **Wind sway:** sprites flagged `sway` are sheared **per pixel row** in the fragment shader. The offset is `floor(wind(t, worldXY) · weight(row))` and the source is sampled within the padded atlas region. Foliage moves in whole-pixel row steps, so clusters keep their shape.
- **Water:** a material id plus animated tiles. Reflections mirror reflective sprites about the water plane (`z → 2·z_w − z`, which flips them below their base row on screen), with per-row ripple offsets, tint and fade.
- **Audio (miniaudio):**
  - **Buses:** one `ma_engine` with sound groups as buses, `master ← {music, sfx, ambience, ui}`.
  - **Spatial sources:** positioned in world coordinates relative to a listener at the camera centre.
  - **Music:** streamed, crossfading on scene or zone change.
  - **Ambience:** zones crossfade looping beds.
  - **Indoors and underwater:** a low-pass filter on the ambience and sfx buses muffles them.
  - **Reverb:** a small Freeverb-style custom node per zone.
  - **Threading:** game code sends commands through a queue; miniaudio's thread never touches the registry.

---

## 12. Game UI

The game UI is pixel-perfect and rendered into the low-resolution UI target with the same pixel scale as the world. It has:
- **bitmap fonts** (BMFont/AngelCode or grid fonts with kerning tables) with colour and wave markup;
- **9-slice panels**, icons and bars;
- a **typewriter text reveal** with per-character events for dialogue blips.

The UI is unlit, optionally palette-quantised, and anchored with layout helpers (anchor, margin, stack). Dear ImGui is never used here: its look, scaling and input model are wrong for pixel-art UI. A retained widget toolkit is out of scope; games build menus from these primitives, in C++ or Lua.

---

## 13. Content pipeline

### 13.1 Tiled conventions (orthogonal maps, JSON `.tmj` / `.tsj`)

| Tiled element | Class / property | Engine meaning |
|---|---|---|
| Map | `levelHeight` (int, default 16), `environment` (file) | Elevation unit; default environment preset |
| Tile layer | class `Height`, property `floor` (default 0) | Painted with the `heights` tileset; each tile carries `level` (0–254) and `shape` (enum). This is the height grid. |
| Tile layer | class `Ground` / `Decor`, properties `floor`, `surface` (`flat`/`upright`), `zOffset` | Visual tiles, placed on the cell's surface height from the Height layer. Terrain is painted with Wang sets. |
| Tile layer | class `CliffFace` | Optional hand-painted cliff faces; they override generated faces cell by cell |
| Object layer | class `Entities` | Each object's class names a prefab. Custom properties override component fields via meta. A tile object's bottom-centre is the foot point. `z` defaults to the ground height. |
| Object layer | class `Collision` | Extra polygons, rectangles and ellipses with `zBottom` and `zTop` |
| Object layer | class `Zones` | Polygons with environment and audio overrides and a priority |
| Object layer | class `Lights` | Point objects with `Light` component properties |
| Tileset tile | collision editor shapes, animation frames, `zTop`, `walkable`, `normalMap`, `emissiveMap` | Per-tile collision with spans, tile animation, material companions |

`obskur_cook tiled-project` writes a Tiled project file whose custom property types (enums and classes) are generated from `entt::meta`. Component fields in Tiled therefore always match the engine. Maps hot-reload: saving in Tiled reloads the running scene and keeps the camera.

### 13.2 Aseprite conventions

- **One `.aseprite` file per sprite.** Tags are animation clips, named `name_dir` (`walk_e`, `walk_n`, …) for directional sets.
- **Slices:** a slice named `pivot` sets the foot point (its pivot), `hit:*` slices are hitboxes, `attach:*` slices are attach points.
- **Material layers** are named `@normal`, `@emissive` and `@depth`. All other layers merge into albedo.
- **Frame events** are written as tag user data (`3:footstep 7:footstep`), or in a sidecar JSON.
- **Export:** `obskur_cook aseprite` runs the Aseprite CLI (`-b --sheet --data --format json-array --list-tags --list-slices`, plus `--layer` or `--ignore-layer` per material channel). It produces PNG + JSON, which **are committed**, so CI and other developers never need Aseprite. Reading `.aseprite` files directly is extension E9.

### 13.3 Other assets

| Asset | Format | Runtime |
|---|---|---|
| Palettes | `.hex`, `.gpl` | Palette plus 64³ OKLab LUT |
| Grading | `1024×32` LUT strip PNG | 3D texture |
| Fonts | BMFont `.fnt` + PNG, or a grid PNG plus a JSON descriptor | Glyph atlas |
| Audio | `.ogg`, `.wav`, `.flac` | miniaudio sounds and streams |
| Prefabs, environments, input bindings | JSON | Meta-deserialised structs |
| Shaders | `.glsl` with engine `#include` | GL programs (variants by `#define`) |

- **Asset manager:** typed `Handle<T>`, load groups per scene, reference counting, a magenta-checker placeholder on failure (logged, never fatal), asynchronous decoding on workers, and hot reload in development builds by polling file modification times.
- **Virtual file system:** a loose `assets/` folder in development; a single packed archive for shipping (later milestone).
- **Placeholder art (`obskur_devart`):** the project has no artist yet, so this C++ tool generates tiles, cliffs, trees, rocks and a 4-direction character from a curated palette, together with analytic normal maps, as PNG + JSON. It exists to verify the engine and keep tests licence-free. It is not meant to represent the final art quality; real Aseprite art replaces it from M4.

---

## 14. Scripting (optional): Lua 5.4 + sol2

- **Scope:** level logic, triggers, quests, cutscenes, dialogue and AI decision layers. Engine systems, physics and rendering stay in C++.
- **`Script` component:** `{ path, instance table }`. Lifecycle callbacks are `on_spawn`, `on_update(dt)`, `on_trigger_enter(other)`, `on_interact(by)` and `on_destroy`. Callbacks run in the `script` phase.
- **Coroutines:** `wait(seconds)`, `wait_until(fn)`, `say(text)`, `move_to(entity, x, y)`. A scheduler resumes them each fixed step, so cutscenes read top to bottom.
- **Curated API:** entity handles; component access through meta (`self.Transform.x`); spawn and destroy; events; scene changes; input actions; audio; random numbers. `math.random` is replaced by the engine's seeded generator to keep determinism.
- **Sandboxing:** only `base`, `coroutine`, `string`, `table`, `math` and `utf8` are opened. No `io` or `os`.
- **Hot reload:** a changed script reloads its chunk and keeps entity state where its table layout allows.
- **Compile time:** sol2 is heavy to compile, so all bindings live in a few translation units of `obskur_script`.

```lua
-- scripts/door.lua
function on_trigger_enter(self, other)
  if other:has("Player") then
    self:play("open"); audio.play("sfx/door_open", self:position())
    wait(0.4)
    scene.change("maps/house_interior.tmj", "door_in")
  end
end
```

---

## 15. Editor and debugging: Dear ImGui

Development builds (`OBSKUR_EDITOR=ON`) include a docking editor, toggled with F1. Shipping builds compile it out completely.

| Panel | Function |
|---|---|
| Viewport | The game rendered to a texture at integer scale. Clicking picks entities through CPU picking. Overlays: grid, chunk bounds, nearness and height under the cursor. |
| Entities | Filterable list (name, tags, components); spawn from prefab; delete |
| Inspector | Edits any component through `entt::meta`; changes apply live; save back to the prefab or environment JSON |
| Environment | Time of day, sun, ambient, fog, wind, weather, LUTs, palette mode, light bands, all with live preview |
| Lights | List with gizmos and radii; solo and mute |
| Render | Buffer viewer (§9.12), pass toggles, per-pass GPU timings, draw-call and instance counts |
| Physics | Box2D debug draw (`b2World_Draw`) annotated with z-spans; body inspector; trigger states |
| Assets | Loaded assets, reference counts, reload buttons, missing-asset report |
| Console | Log with filters; Lua REPL when scripting is on |
| Profiler | Frame-time graph and phase timings; Tracy connection when enabled |

**Map structure stays in Tiled.** The ImGui editor tunes, inspects and saves presets. It does not duplicate a map editor (a full in-engine level editor is extension E3).

---

## 16. Build, testing and verification

### 16.1 Build

- **Tools:** CMake ≥ 3.28, Ninja, and one of: MSVC 2022 (17.10+), Clang 17+ / AppleClang 15+, GCC 13+.
- **Presets** in `CMakePresets.json`: `windows-msvc`, `macos-clang`, `linux-gcc`, `linux-clang`, each in `debug` / `release` / `dev` (release with editor) variants, plus `asan` (ASan + UBSan) on Linux and macOS.
- **Compiler flags:** warnings as errors in CI (`/W4`, `-Wall -Wextra -Wpedantic`). No fast-math in `obskur_sim`. `clang-format` and `clang-tidy` configs live in the repository.
- **Dependencies:** `cmake/Dependencies.cmake` holds every pinned `FetchContent_Declare` from §5.1. glad output is generated once and committed under `third_party/glad/`.
- **CI** (GitHub Actions):
  - Windows, macOS and Linux each build and run the unit tests.
  - Linux additionally runs the golden render tests under Xvfb with Mesa llvmpipe, plus the ASan job.

### 16.2 Tests

| Layer | Tool | What it covers |
|---|---|---|
| Unit | doctest (`obskur_tests`, headless, links only `obskur_sim`) | Nearness and projection maths, terrain → geometry, cliff rules, Tiled and Aseprite import, prefab and meta serialisation, physics height rules (step-up, ledge policies, bridges, jumping onto ledges, 3D triggers), event ordering, OKLab and LUT generation, Lua bindings |
| Render golden | `obskur_render_tests`: hidden SDL window, GL 3.3 core | Deterministic scenes driven by `Engine::step(n)`. The low-resolution framebuffer is read *before* upscale and compared to committed PNG goldens, exactly or with a per-channel tolerance of 1 or less. |
| Invariants | render tests | Texel integrity (random sprite placements reproduce source texels exactly) · neutral-light identity · palette closure · determinism (two runs give identical frames) |
| Replays | input recordings + `Engine::step` | Regression scenes: same inputs, same frame hashes |

### 16.3 Verified in this environment (2026-12-14)

- **SDL 3.4.22** built from source. A C++20 program (GCC 13, `std::format`) created a hidden window with an **OpenGL 3.3 core** context under **Xvfb + Mesa 25.2 llvmpipe**.
- Everything the G-buffer design needs works there: **3 colour attachments (2×RGBA8 + RGBA16F) plus a sampleable DEPTH24 texture**, a `2048×2048×4` texture array, and a `#version 330 core` program with three outputs and `gl_FragDepth`.
- Readback was exact: albedo `255 128 64 255`, an HDR value of `2.5` kept in RGBA16F, and depth `0.25`.
- **Box2D 3.2 headers** confirm the following, which §8 relies on:
  - the pre-solve callback disables a contact through `pointCount = 0`, runs only for awake dynamic bodies, and must be thread-safe;
  - `b2SetLengthUnitsPerMeter` exists;
  - the mover API exists;
  - world snapshots exist.
- **sol2 3.5.0** compatibility headers stop at Lua 5.4, hence Lua 5.4.9. **EnTT 4.0.0** requires C++20 and provides meta, dispatcher, snapshot and organizer.
- Software rendering means **performance numbers from CI are meaningless**. Performance is measured on real GPUs with the editor profiler and Tracy.

---

## 17. Performance budgets (mid-range laptop iGPU, 60 Hz)

| Item | Budget |
|---|---|
| Whole frame | < 8 ms (half of the 16.6 ms frame) |
| Fixed-step simulation incl. Box2D | ≤ 2 ms with 2,000 dynamic bodies |
| Extraction and upload | ≤ 1 ms for 20,000 instances |
| GPU, all passes at 640×360 | ≤ 4 ms |
| Draw calls | < 40 |
| Heap allocations per frame in the engine | 0 in steady state (frame arenas) |

---

## 18. Public API sketch (C++)

```cpp
#include <obskur/obskur.hpp>
using namespace obskur;

struct PlayerTag {};

void playerControl(SystemContext& ctx) {
    const glm::vec2 move = ctx.input.axis("move");
    for (auto [e, body, anim] : ctx.registry.view<Body, Animator, PlayerTag>().each()) {
        body.velocity = move * 90.0f;
        if (ctx.input.pressed("jump") && body.onGround) body.vz = 160.0f;
        anim.play(glm::length(move) > 0.0f ? "walk" : "idle", facingFrom(move));
    }
}

class Forest final : public Scene {
public:
    void load(AssetGroup& assets) override {
        assets.require<TileMap>("maps/forest.tmj");
        assets.require<SpriteSheet>("sprites/hero.json");
    }
    void enter() override {
        setMap("maps/forest.tmj");
        const auto hero = spawn("hero", {320.0f, 480.0f, 0.0f});
        camera().follow(hero, {.deadzone = {24, 16}, .lookahead = 12});
        env().timeOfDay = 18.5f;               // drives sun angle and colour, ambient, LUT blend
        env().weather   = Weather::LightRain;
        systems().add(Phase::Gameplay, playerControl);
    }
};

AppDesc obskurMain(std::span<char*>) {
    return {
        .title      = "Forest demo",
        .resolution = {.width = 640, .height = 360, .scaleMode = ScaleMode::IntegerExpand},
        .world      = {.tileSize = 16, .levelHeight = 16},
        .render     = {.camera = CameraMode::Pixel, .shadows = ShadowQuality::Heightfield,
                       .lightBands = 5, .palette = "palettes/dusk.hex"},
        .firstScene = makeScene<Forest>(),
    };
}
```

---

## 19. Repository layout

```
obskurengine/
├─ CMakeLists.txt · CMakePresets.json · .clang-format · .clang-tidy · .gitattributes
├─ cmake/                 Dependencies.cmake · Warnings.cmake · Sanitizers.cmake
├─ docs/                  ARCHITECTURE.md · guides (Tiled, Aseprite, scripting)
├─ engine/
│  ├─ include/obskur/     public headers (obskur.hpp + per-module)
│  └─ src/
│     ├─ core/  platform/  gfx/  render/  audio/  script/  editor/  app/
│     └─ sim/   assets/  world/  physics/  scene/  anim/  particles/  fx/  input/
├─ shaders/               common/ (projection, nearness, normals, bayer, oklab, lights) · passes/
├─ third_party/glad/      generated GL 3.3 core loader (everything else via FetchContent)
├─ apps/                  sandbox/ · demos/ (one per milestone)
├─ tools/                 cook/ (aseprite, tiled-project, lut, palette) · devart/ · tiled/ (project, extensions)
├─ assets/                devart output · sample maps · palettes · fonts · scripts
└─ tests/                 unit/ · render/ (scenes + goldens/)
```

---

## 20. Roadmap

Each milestone ends with a runnable demo, CI passing on all three operating systems, and an updated document. The ImGui overlay exists from M0, and every milestone adds its debug panels.

| M | Milestone | Scope | Acceptance |
|---|---|---|---|
| **0** | Foundations | CMake, presets, pinned dependencies, CI matrix. SDL3 app via main callbacks, GL 3.3 context via glad, fixed-step loop, logging, doctest, golden-test harness (hidden window, readback, PNG compare), ImGui overlay with frame stats. | Builds on Windows, macOS and Linux; one unit test and one golden test pass in CI |
| **1** | Pixel-perfect 2D | `gfx` RAII layer, texture arrays plus `stb_rect_pack`, instanced quads, low-res target plus integer upscale (all scale modes), camera (pixel and smooth), first `devart` | Texel-integrity test; 10k sprites in ≤ 3 draw calls |
| **2** | 3/4 projection and depth | Nearness planes, depth buffer, upright and flat surfaces, height grid → chunk tops and cliff faces, bias rules | §4.5 worked-example scenes pass as goldens |
| **3** | Simulation | EnTT scene, phases, dispatcher, meta registration; input actions (keyboard and gamepad); Box2D integration with height-aware contacts and the vertical solver; 3D triggers; extraction with interpolation | Controllable character on multi-level terrain; physics height-rule suite green |
| **4** | Content | Aseprite import and animation (directional, events, slices); Tiled import per §13.1; Tiled project export; cliff rules; hot reload of textures, shaders, maps | A Tiled-authored map renders and reloads live, with an animated hero |
| **5** | Lighting | G-buffer, normal and emissive maps plus defaults, hemisphere and sun, point and spot light quads, banding and dither, translucent forward pass, render debug panel | Neutral-light identity holds; lighting goldens |
| **6** | Shadows and grounding | Contact/blob decals, silhouette shadows, heightfield with dithered ray-marched sun and light shadows | Shadow goldens; GPU budget met on real hardware |
| **7** | Colour and atmosphere | OKLab palette LUT plus dither, grading LUTs, time-of-day cycle, height fog, cloud shadows, light shafts, bloom, environment panel | Palette-closure test; day/night demo |
| **8** | Living world | Particles, weather, wind sway, water and reflections, palette cycling, occlusion reveal, zones | A forest-and-river showcase scene |
| **9** | Game layer | miniaudio (buses, spatial, ambience zones, reverb), pixel UI and fonts, dialogue text, save/load (EnTT and Box2D snapshots), transitions | A small vertical-slice demo |
| **10** | Editor and scripting | Full ImGui editor panels (§15); Lua 5.4 + sol2 bindings, coroutines, hot reload | The vertical slice's door, quest and cutscene logic runs in Lua |
| **11** | Hardening and shipping | Tracy, performance pass, packed asset archive, packaging (Windows zip/installer, macOS `.app`, Linux AppImage), API docs | All §17 budgets met on reference hardware |

---

## 21. Risks

| Risk | Mitigation |
|---|---|
| macOS has deprecated OpenGL (it stops at 4.1, and Apple could remove it) | GL confined to `gfx`/`render` (§5.2); portable subset (§9.1); SDL_GPU backend as extension E4 |
| Procedural placeholder art cannot show the final aesthetic, and the look depends on authored content | The Aseprite path arrives in M4. Authoring guides. Sheet linter in `obskur_cook`. |
| Box2D is 2D, so the height layer could misbehave in edge cases (fast falls past ledges, stacked floors) | All contact decisions go through one documented rule (§8.2) and a dedicated test suite. The mover API is available as a kinematic fallback. |
| The billboard approximation fails for wide or volumetric props | Block props, depth-offset maps, `depthBias`, and reveal (§4.6) |
| The heightfield stores one z-span per texel, so overhangs and bridges cast approximate shadows | Per-light opt-in; tags to exclude occluders; contact AO as the baseline |
| EnTT 4.0 is a new major version (July 2026) | Pinned tag; EnTT usage concentrated in `sim/`; fallback to the 3.16 line is a contained change |
| sol2 compile times and its Lua 5.4 ceiling | Bindings isolated in `obskur_script`; scripting is optional; Lua 5.4.9 pinned |
| Golden images differ between llvmpipe and real GPUs | Goldens come from CI llvmpipe; comparison of the pre-upscale framebuffer with a tolerance of 1 or less; GPU-specific paths kept minimal |
| Smooth camera vs pixel grid wobble | `pixel` mode as the default; the trade-off is documented (§4.7) |
| Scope creep: an engine is unbounded | Milestones are vertical slices; anything beyond M11 is an explicit extension (§22) |

## 22. Extensions (deliberately out of the initial roadmap)

- **E1:** indexed/ramp shading mode. Sprites are stored as ramp indices, and light selects a shade along artist-defined hue-shifted ramps.
- **E2:** dimetric (diamond) isometric projection.
- **E3:** a full in-engine level editor in ImGui.
- **E4:** SDL_GPU rendering backend (Metal, Vulkan, D3D12).
- **E5:** GPU particles via transform feedback.
- **E6:** screen-space sun shafts through foliage.
- **E7:** pre-baked pixel-art rotation cache.
- **E8:** chunk streaming for very large worlds.
- **E9:** reading `.aseprite` files directly.
- **E10:** web build via Emscripten + WebGL2, which the portable GL subset keeps open.

## 23. Decision log

| Date | Decision | Change |
|---|---|---|
| 2026-12-13 | v0.1 | Initial baseline: TypeScript + WebGL2, custom ECS, LDtk |
| 2026-12-14 | v0.2: D1–D3, D7–D14 | Switched to C++20, SDL3, OpenGL 3.3 core, GLM, EnTT 4, Box2D 3.2 with a height layer, Tiled, Aseprite, Dear ImGui, miniaudio, Lua 5.4 + sol2, CMake + FetchContent, doctest + golden tests on Mesa llvmpipe. Projection, depth, lighting and colour design (D4–D6, §3–4, §9) unchanged. |
