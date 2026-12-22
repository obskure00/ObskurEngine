# ObskurEngine: Architecture

**Status:** design baseline v0.4. See the [roadmap](ROADMAP.md) for implementation through M15 and the proposed continuation through M28. v0.4 replaces the oblique 3/4 projection with 2:1 pixel-art isometric (D4, §4) and adds the gaps found against the reference picture (§1.2). v0.2 replaced the TypeScript/WebGL2 baseline (v0.1) with a C++20 stack. v0.3 widens the scope from a runtime to a complete engine for building entire RPGs: it adds the RPG framework (§15), game projects and shipping (§16), the data, dialogue and localisation pipeline, a UI widget toolkit, and RPG editor tooling. The projection, depth, rendering and lighting design is unchanged. Every later change to a decision in §2 gets an entry in the decision log (§25).

**Target:** a complete engine for building entire **action RPGs** in detailed 2D pixel art, with a fixed, elevated 3/4 top-down camera and a 2:1 pixel-art isometric projection. The look relies on high-resolution pixel art, intricate pixel clustering, carefully controlled palettes, atmospheric lighting and painterly pixel shading. "Complete" means a team can go from an empty folder to a shipped game: author maps, sprites, data, dialogue and quests with standard tools and the built-in editor, script game logic, play-test with live reload, and package the game for Windows, macOS and Linux, without changing engine code.

---

## 1. The target style, translated into engine requirements

| Visual trait | What it demands from the engine |
|---|---|
| **Fixed, elevated 3/4 camera; 2:1 isometric projection** | A diamond ground grid with walls and cliffs that show two faces (south and east). A true 3D world model (x, y, z) behind a 2D image: height levels, cliffs, stairs, bridges, jumping and falling. Characters, props and terrain must occlude each other correctly at every pixel. The camera never rotates and has no perspective. |
| **High-resolution pixel art** | A fixed low-resolution framebuffer (default 240×135, the reference picture's size; set per game) where 1 art texel = 1 framebuffer pixel, then an integer upscale to the display. Large sprite and tile counts per frame. |
| **Intricate pixel clustering** | *Texel integrity*: sprites are never scaled, rotated or placed between pixels. All motion and deformation (wind, water ripple) works in whole-pixel rows, so hand-placed clusters survive intact. |
| **Carefully controlled colour palettes** | Palettes are first-class assets. Optionally, final output is quantised to the palette (nearest colour in OKLab plus ordered dither). Also needed: grading LUTs, palette cycling and palette swaps. |
| **Atmospheric lighting** | Per-pixel dynamic lighting at framebuffer resolution: hemisphere ambient, sun/moon tied to time of day, point and spot lights with real height, emissive pixels, shadows, height fog, cloud shadows, light shafts, bloom and weather. |
| **Painterly pixel shading** | Optional normal and emissive maps per sprite. Light falls off in bands with dithered transitions instead of smooth gradients. Cool ambient and warm key light give hue-shifted shading. Colour grading. Neutral lighting never alters the artist's pixels. |

Everything in §3–§14 exists to serve these six rows.

### 1.1 The target game, translated into engine requirements

The engine ships an RPG framework on top of the style engine. These are the RPG traits it must support out of the box:

| RPG trait | What it demands from the engine |
|---|---|
| **Real-time action combat** | Hit and hurt boxes per animation frame (from Aseprite slices), height-aware overlap tests, a damage pipeline with stats, elements and resistances, knockback through Box2D, hitstop, invulnerability frames, abilities with costs and cooldowns, projectiles that fly in 3D, and combat feedback (flash, shake, damage numbers). |
| **Characters that grow** | Attributes and derived stats, a modifier stack, levels and experience curves, status effects, equipment that changes both stats and the sprite (layered paper-doll sprites, palette swaps). |
| **Items and economy** | Item definitions, stacking inventories, currency, loot tables, pickups and chests, shops. |
| **Enemies and companions** | Navigation over multi-level terrain, perception that respects height and walls, data-defined AI behaviour, spawners and encounters, bosses with phases, party members that follow and fight. |
| **Story** | Branching dialogue with conditions and choices, quests with stages and objectives, a journal, cutscenes, NPCs with barks and simple schedules, a world state (flags and variables) that all of these read and write. |
| **A persistent world of many maps** | Map transitions with spawn points, a world clock that runs across maps, per-map persistent object state (opened chests stay open, defeated bosses stay defeated), save slots with versioned formats and migrations. |
| **Full game flow** | Title screen, new game, options (audio, video, rebinding, language, accessibility), pause and character menus, game over and continue, credits. All gamepad-navigable. |
| **Authoring at scale** | Game data as validated, hot-reloadable records with a built-in database editor; dialogue in a standard narrative tool (Ink); string tables for localisation; content validation in CI; debug and balance tools; a project template; one-command packaging. |

The engine stays genre-shaped but not genre-locked: everything in §15 is optional at the game level, and game code can replace any RPG system with its own.

### 1.2 Reference look (checked 2026-12-14)

The owner supplied one picture as the exact target look for games made with the engine: a dusk courtyard in front of a ruined stone chapel, a rider on a horse, a glowing white tree, a wall torch, fences, pots, standing stones, flagstones, dense grass and a raised stone ledge in the foreground. Measured from the image: it is drawn at **240×135** art pixels (shown at exactly 8× on a 1920×1080 screen) in **2:1 isometric** (diamond paving, fences on 2:1 diagonals, walls showing two faces), with a dark, muted palette (mean saturation ≈ 0.27, mean value ≈ 0.35) and hand-placed, hue-shifted shading.

| Trait in the picture | Covered by | Status |
|---|---|---|
| 2:1 isometric ground, two-faced walls and cliffs | §4, D4, §10.2, §13.1 | **Changed in v0.4.** v0.3 was oblique 3/4, which cannot show a diamond grid or two wall faces. |
| 240×135 internal resolution | `game.json` resolution, §9.12 scale modes | Covered. 1080p is 8×, 1440p letterboxes or expands at 10×. |
| Warm, flickering wall torch lighting the stone and door | §9.7 point lights with height, flicker, banding | Covered (M5.4–M5.5) |
| Glowing tree whose light pools on the grass around it | §9.7 emissive and bloom; **light sprites** and **emitter slices** | **Gap, added:** in v0.3 emissive pixels glowed but lit nothing around them (M5.7). |
| Soft halo around the tree and torch flame that stays pixel art | §9.5 bloom | **Gap, added:** bloom output is banded and dithered, with per-sprite emissive strength (M7.6). |
| Dark, muted, hue-shifted palette; darker edges of the frame | §9.11 grading, palette mode, hemisphere ambient | Covered; **vignette added** (M7.2). A `dusk` environment preset ships with M7. |
| Characters behind and in front of fences, stones, pots, walls | §4.3–§4.6 nearness planes and depth | Covered; diagonal fences and walls need **segment uprights** (M4.6). |
| Raised stone ledge in the foreground, door steps | §10 height grid, cliff faces, ramps and stairs | Covered (M2.3–M2.4) |
| Dense grass, flowers and pebbles over the whole ground | Tiled Decor tiles, wind sway | **Gap, added:** a scattered **ground-cover layer** with actor bending (M8.3). |
| Fireflies, pollen, embers in the light | §11 particles | **Gap, added:** **emissive particles** and ambient emitters (M8.1). |
| A rider on a horse | Paper-doll layers and `attach:*` slices (§15.4, §13.2) | Shared rider depth, optional [personal mount](PROJECT_RUNTIME.md#personal-mounts) and travel rules (M26.4). |
| Dark tree line framing the top of the frame | Backdrop layers, height fog, occlusion reveal | Covered (M7.5, M7.4, M8.7) |

The M8 showcase (roadmap M8.8) includes a dusk courtyard built to this checklist with engine devart, as the style acceptance test. As built: `demo_m8 --capture-frames --shot dusk_courtyard.png` at 240×135, from the map `assets/maps/demo_m8` (its art drawn by `make_demo_m8.py`) and the `dusk` preset blended by the map's zones (§10.5):

![The dusk courtyard of the M8 showcase at 240×135](images/dusk_courtyard.png)

Against the checklist: the chapel's two walls with a flickering wall torch, the glowing tree with its light pool and banded bloom, fences on both 2:1 diagonals, pots and standing stones with depth, diamond paving, the raised stone ledge in the foreground, grass cover and fireflies. The rider on a horse stays extension E18.

---

## 2. Key decisions

| # | Decision | Chosen | Alternatives considered | Rationale |
|---|---|---|---|---|
| D1 | Language and platforms | **C++20** for all engine and core game logic. Targets: Windows, macOS, Linux desktop. | C++17; Rust | C++20 is the project requirement. Concepts, `std::span`, designated initialisers and `std::format` remove most boilerplate. EnTT 4 requires C++20 anyway. C++ modules are not used, because tooling support across MSVC, Clang and GCC with CMake is still uneven. |
| D2 | Platform layer | **SDL3** for window, OpenGL context, input, gamepads, timing, filesystem paths, file dialogs, and the main-loop callbacks | GLFW + custom code | One library covers everything the platform layer needs, gamepad mappings included. SDL's main callbacks also keep an Emscripten or web port open. |
| D3 | Graphics API | **OpenGL 3.3 core**, restricted to the subset that OpenGL ES 3.0 and WebGL2 also have (§9.1) | OpenGL 4.5 DSA; Vulkan; SDL_GPU | 3.3 is the highest version available everywhere, macOS included (it stops at 4.1). It covers every rendering technique in this design: MRT, sampleable depth, RGBA16F, texture arrays, 3D textures, instancing, UBOs, MAX blending. Staying inside the ES 3.0 subset keeps a web build possible. All GL code lives in one layer, so a future SDL_GPU backend for Metal, Vulkan or D3D12 stays possible (E4). |
| D4 | Projection | **2:1 pixel-art isometric:** `screen = (x − y, (x + y)/2 − z)`, so a T×T cell is a 2T×T diamond and one level of height is L pixels. Isolated behind one module and one GLSL include. (v0.4; v0.3 was oblique 3/4.) | Oblique 3/4, `screen = (x, y − z)` (v0.3 baseline, now extension E2); true 30° isometric | The owner's reference picture (§1.2) is 2:1 isometric: diamond paving, fences on 2:1 diagonals and walls showing two faces. 2:1 is the standard pixel-art isometric because its edges are clean two-pixel steps. The nearness-plane depth design (D5) is unchanged: depth stays a linear function of screen position on every planar surface, so only the constants change. |
| D5 | Visibility and sorting | **GPU depth buffer.** Depth is computed analytically for each surface from world geometry. Every quad is screen-aligned and texel-aligned. | CPU y-sort; topological sorting of sprites | Per-pixel correct occlusion between terrain, cliffs, props and characters, with no sorting bugs. Y-sort turns out to be a special case of the rule (§4.5). |
| D6 | Lighting | **Deferred, at framebuffer resolution.** A G-buffer, then lights drawn as screen quads into an RGBA16F light buffer. | Forward per-sprite lighting; baked light maps | The cost scales with screen area, not with sprite count, and lighting is naturally pixelated. World position is reconstructed from depth, so lights have true 3D height. |
| D7 | Entity–component system | **EnTT 4.0.** Components are plain structs, registered with `entt::meta` for reflection. | A custom sparse-set ECS | EnTT is the proven sparse-set ECS. Its meta system, event dispatcher, snapshot support and system organiser cover reflection, events, save games and scheduling without custom infrastructure. |
| D8 | Collision and physics | **Box2D 3.2** for everything in the xy plane. A thin engine layer adds height (z): ground height, gravity, step-up, ledges and height-aware contact filtering (§8). | A custom 2.5D kinematic solver; Box2D 2.4 | Box2D gives robust sliding, pushing, sensors, ray and shape casts, a character mover, snapshots and cross-platform determinism. Its pre-solve hook lets the engine enable or disable contacts every step based on height, so Box2D can serve a 2.5D world. |
| D9 | Content tools | **Tiled 1.12** (maps, JSON `.tmj`/`.tsj`) and **Aseprite** (sprites and animation, JSON + PNG export). Engine-owned runtime importers and a separate authoring document for the subset in §17. | LDtk; replacing Tiled | These are the standard pixel-art tools. Importers isolate the engine from tool format changes. §13 defines the authoring conventions. |
| D10 | Editor and debugging | **Dear ImGui** (docking branch), built into development builds and toggled at runtime. Excluded from shipping builds. | A separate editor application | Inspecting and tuning the live game (lights, atmosphere, components) is where most iteration happens. Map editing stays in Tiled, with hot reload. ImGui is **not** used for in-game UI (§12). |
| D11 | Audio | **miniaudio** (`ma_engine`) | SDL3 audio; OpenAL Soft; FMOD | Single-file, permissive licence. Built in: mixing, sound groups as buses, spatialisation, streaming, filters and decoders. |
| D12 | Scripting | **Lua 5.4 + sol2**, optional behind a CMake option. Gameplay-level logic only. | No scripting; LuaJIT; Lua 5.5 | Fast iteration on quests, cutscenes and dialogue through coroutines and hot reload. Lua 5.4, because sol2 3.5.0 supports Lua 5.1–5.4 only (verified in its compatibility headers). Engine systems and hot loops stay in C++. |
| D13 | Build and dependencies | **CMake + Ninja** with `CMakePresets.json`. Dependencies are fetched with `FetchContent`, pinned to exact tags in a single file. | vcpkg; Conan; git submodules | A single `cmake --preset` builds on all three operating systems with nothing pre-installed except a compiler and CMake. `FETCHCONTENT_TRY_FIND_PACKAGE_MODE` still allows system or vcpkg packages when wanted. |
| D14 | Testing | **doctest** for unit tests. Golden-image render tests use a hidden SDL window, read back the low-resolution framebuffer, and run on Linux CI with Mesa's software OpenGL renderer (llvmpipe) under Xvfb. | GoogleTest; Catch2; no render tests | doctest compiles fast. Render tests are what keep a pixel-exact engine honest. §18 records the verification. |
| D15 | Engine scope | **A complete action-RPG engine:** style engine (§3–§14), RPG framework (§15), game projects and packaging (§16), and RPG authoring tools (§17). Real-time action combat is the built-in combat model. | Runtime only, games build their own RPG systems; turn-based battles as the built-in model | The goal is to build entire RPGs without engine work per game. Real-time combat reuses what the engine already has: height-aware Box2D, jumping, per-frame Aseprite slices and triggers. A turn-based battle module stays an extension (E11). |
| D16 | Game projects | **Data-driven game projects run by a stock runtime.** A game is a project folder (`game.json`, maps, sprites, data, dialogue, scripts) run by the prebuilt `obskur_player`. Game-specific C++ is optional: a game module linked into a custom player build. | Every game is a C++ executable that links the engine; a separate editor application | Designers and writers can build and play a whole game without a compiler. C++ stays available for systems that need it. Development builds of the player include the ImGui editor (D10), so the player is also the editor. |
| D17 | Game data | **Typed records in JSON files** under `data/`, one record type per C++ struct, registered through `entt::meta` like components. Records have stable string ids and typed references (`Ref<Item>`). Validated on load and by `obskur_cook validate` in CI; hot-reloaded; edited in the built-in database editor or any text editor. | Spreadsheets as the source of truth; SQLite; Lua tables | JSON diffs and merges well in git, and the same meta registration already drives serialisation and the inspector (§7.2). Spreadsheet import is possible later through `obskur_cook`. |
| D18 | Dialogue | **Ink**, authored in Inky, compiled to `.ink.json` with `inklecate`, run by **inkcpp**. Ink variables are bound to the world state; Ink external functions call into the RPG framework. Compiled JSON is committed, so CI does not need `inklecate`. | Engine-owned dialogue graph format with a node editor; Yarn Spinner; dialogue in Lua only | Ink is a mature, widely used narrative language with branching, conditions, state and tags, and writers already know it. inkcpp is an MIT-licensed C++ runtime that is actively maintained. A node editor would be a large tool to build and maintain. |
| D19 | Saves | **Game-state saves**, not registry dumps. A save holds the world state, party, inventories, quest state, Ink story state, per-map object deltas keyed by persistent ids, the current map and position, and play time. Saves are versioned JSON with migration functions. EnTT and Box2D snapshots remain for in-session quicksaves, tests and replays only. | Whole-scene EnTT + Box2D snapshots as save files (v0.2) | Maps are reloaded from Tiled on entry, and content changes between game versions. A snapshot of the registry breaks when a map or prefab changes; a game-state save survives patches and stays small. |
| D20 | Game UI toolkit | **A small retained widget toolkit** (`ui`): panels, labels, lists, grids, buttons, sliders, tabs, scroll views, with focus navigation for gamepad and keyboard, themed by 9-slices and bitmap fonts, drawn on the pixel grid (§12). | Immediate-mode primitives only (v0.2); RmlUi; Dear ImGui | An RPG has dozens of menus: inventory, equipment, shops, journal, save slots, options. Building each from primitives repeats focus and layout logic. RmlUi brings HTML/CSS layout that does not fit a 640×360 pixel grid. |
| D21 | Navigation | **Grid navigation derived from the height grid** and colliders: per-agent-size walkability with step-up rules, A* with path smoothing, chunk-local rebuilds, and steering through Box2D. | Recast/Detour navmesh; hand-placed waypoints | The height grid is already the single source of truth (§10.1). A grid built from it is exact, cheap to rebuild on hot reload, and needs no extra library. |
| D22 | Localisation | **String tables** (CSV with one column per locale, cooked to JSON), referenced by key from data, UI and Ink line tags. Fonts declare glyph coverage per locale. | Inline text; gettext `.po` | CSV opens in any spreadsheet tool translators already use. Keys keep data and dialogue language-neutral. |

---

## 3. The style contract (engine invariants)

These are enforced by code and covered by automated tests (§18).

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

- **World units.** 1 unit of height (z) is 1 art pixel on screen. Horizontally, 1 unit along x or y moves 1 pixel across and ½ pixel down or up on screen (§4.2). Box2D uses the same unit with `b2SetLengthUnitsPerMeter(16)`, so physics needs no conversions (§8).
- **Axes:** +x = east (screen down-right), +y = south (screen down-left), +z = up. North is screen up-right and west is screen up-left. South and east face the viewer.
- **Tile size:** `T = 16` by default (configurable, even). Cell `(cx, cy)` covers `x ∈ [cx·T, (cx+1)·T)` and `y ∈ [cy·T, (cy+1)·T)`. On screen a cell's top is a **2T×T diamond** (32×16 px by default).
- **Elevation:** a level is `L = T` pixels tall by default (configurable), so a one-level block is drawn as a 32×32 px cube by default.
- **Entity anchor:** an entity's position `(x, y, z)` is its **foot point**, where it touches the ground. A sprite's pivot is the foot point inside its image.
- **Screen-relative input:** stick up moves toward screen up, which is world `(−1, −1)` normalised. Directional sprite sets use 4 or 8 screen directions (§11).

### 4.2 Isometric projection

```
sx = (x − y) − camX
sy = ((x + y)/2 − z) − camY          (pixel row, 0 = top of the framebuffer)
```

All points on the line `(x + t, y + t, z + t)` land on the same pixel. That line is the view ray; larger `t` means closer to the camera. Consequences:

- A **flat surface** (floor, cliff top) at height z₀ is a diamond grid: cell edges run on 2:1 diagonals.
- A **south-facing upright** (normal +y, such as a south cliff face) runs down-right on screen; an **east-facing upright** (normal +x) runs down-left. Both are visible and drawn by the artist in projection.
- North- and west-facing surfaces face away from the camera and are never drawn.
- A **billboard** (characters, trees, most props) is an upright card through the foot point that faces the camera: it spans the world direction `(1, −1, 0)` (screen horizontal) and z (screen vertical), so it keeps 1:1 texel scale.

Every quad stays a **screen-aligned rectangle**. Tiles, faces and walls are drawn in projection inside rectangular images with transparent corners, exactly as isometric pixel art is authored.

### 4.3 Nearness and depth

The **nearness** of a world point is its distance along the view ray, up to a constant scale:

```
n = x + y + z          (larger = closer to the camera)
```

Combined with §4.2, this gives **`n = 2·sy + 3·z`**. Every planar surface therefore has nearness that is a linear function of screen position:

| Surface | Defined by | Nearness at screen (sx, sy) |
|---|---|---|
| Flat (floor, cliff top, rug, water) | height z₀ | `n = 2·sy + 3·z₀` |
| South-facing upright (south cliff face, wall along x) | y₀ | `n = 1.5·sx − sy + 3·y₀` |
| East-facing upright (east cliff face, wall along y) | x₀ | `n = −1.5·sx − sy + 3·x₀` |
| Billboard (character, tree, pot) | foot `(x₀, y₀)` | `n = 1.5·(x₀ + y₀) − sy` |
| Any plane (ramps, stairs, roofs, diagonal walls) | plane equation | `n = a·sx + b·sy + c` |

**Each render quad carries a nearness plane `(a, b, c)`**, stored over projected world coordinates `(x − y, (x + y)/2 − z)` (the formulas above with the camera at the origin), so planes of static geometry stay valid as the camera moves; the shader adds the camera back. The fragment shader evaluates it at the pixel centre and writes the depth, so quads with the same plane give bit-identical depth and ties resolve in submission order (§4.7); interpolating from the corners could differ by an ulp between quads. Sprite shaders already discard transparent texels, which rules out early depth tests, so this costs nothing extra. A sprite can optionally supply a per-texel offset map for volumetric props (§4.6), which that shader variant adds to the plane's nearness.

**Depth buffer mapping** (24-bit depth texture, depth test `GL_LEQUAL`):

```
nMin = 2·camY + 3·zMin − pad
nMax = 2·(camY + H) + 3·zMax + pad
D    = (nMax − n) / (nMax − nMin)          (nearer → smaller D)
```

`zMin` and `zMax` are the world's height bounds. Over a range of a few thousand units, 24 bits resolve about 1/4000 px, so z-fighting comes only from exact ties, which §4.7 handles.

### 4.4 Reconstructing the world position of any pixel

From pixel `(col, row)` (row 0 at the top; the shader flips `gl_FragCoord.y`) and its depth `D`:

```
n  = nMax − D·(nMax − nMin)
sx = camX + col + 0.5
sy = camY + row + 0.5
z  = (n − 2·sy) / 3
x  = sy + z + sx/2
y  = sy + z − sx/2
```

The G-buffer therefore needs **no position target**. Lights, shadows, fog and cloud shadows all get exact 3D positions from the depth texture.

### 4.5 Why one rule replaces all sorting (proof sketch)

- **Billboard vs billboard** (two characters): `n_a − n_b = 1.5·((x₀+y₀)_a − (x₀+y₀)_b)` on every overlapping row. This is the isometric depth sort by `x + y`, so classic isometric sorting is a special case.
- **Billboard standing on a flat surface:** at the foot row `sy_b = (x₀ + y₀)/2 − z₀` both have `n = x₀ + y₀ + z₀`. Above it the billboard's nearness rises and the floor's falls, so the billboard wins on every row it covers and is never cut by the floor it stands on. The foot row ties; see §4.7.
- **Billboard behind a raised block** (character on low ground north or west of it): the block's top and faces are nearer on every pixel they share, so the lower body is hidden and the upper body shows above the block's silhouette, which is physically correct. A block *behind* the character never wins.

**Worked example** (T = 16, L = 16; camera at the origin). A raised block covers `x, y ∈ [0, 32)` at `z = 16` (2×2 cells). Its visible faces are the south face at `y = 32` and the east face at `x = 32`. Ground at `z = 0` lies around it.

| Thing | Nearness |
|---|---|
| Block top (flat, z₀ = 16) | `2·sy + 48` |
| South face (y₀ = 32) | `1.5·sx − sy + 96` |
| East face (x₀ = 32) | `−1.5·sx − sy + 96` |
| Ground (flat, z₀ = 0) | `2·sy` |
| Hero on the ground at (40, 40), foot pixel (0, 40) | `120 − sy` |

At pixel (−4, 22), which is the south-face point (28, 32, 8), the hero (98) beats the face (68). At (4, 22), the east-face point (32, 28, 8), the hero (98) again beats the face (68). The hero stands in front of the block's corner.

Put the hero on the block at `(16, 16, 16)`, foot pixel (0, 0). Its nearness is `48 − sy`. At row −8 it beats the block top (`56 > 32`), and at the foot row both are 48 (the ε tie of §4.7).

Put the hero behind the block at `(−8, −8, 0)`, foot pixel (0, −8). At pixel (0, −12), the block-top point (4, 4, 16) has nearness 24 and the hero −12, so the block hides the hero's lower body. The block's top vertex is at row −16, so the hero shows on the rows above it.

Finally, put a pillar billboard at `(48, 48)` and the hero just behind it at `(44, 44)`. The pillar's nearness `144 − sy` beats the hero's `132 − sy`, so the hero is occluded.

These cases become golden render tests in milestone M2.

### 4.6 Where billboards are wrong, and the tools to fix it

An upright billboard treats a volumetric object as a flat card at its base line. That is fine for characters, trees and most props. The cases where it fails each have a dedicated fix:

| Case | Tool |
|---|---|
| Fences, walls and ledges that run in any direction | **Segment uprights:** an upright quad whose base is a line segment `(x₀, y₀) → (x₁, y₁)` in the xy plane. Its nearness plane comes from the segment and the vertical (`planeThrough`), and its Box2D collider is the same segment. Walls along x or y are the special cases in the table of §4.3. |
| Wide, deep objects (tables, carts, market stalls) | **Block props:** one image of a `w × d × h` box split into a flat top quad and south- and east-facing upright quads, each with its own nearness plane. |
| Irregular volumes (a boulder, a building with an overhanging roof) | **Depth-offset map:** the alpha channel of the normal map (the parallel material array, §9.4) stores a signed per-texel offset Δ toward the camera, in floor rows: the texel is as much nearer as a floor point one screen row lower per unit of Δ. The shader adds `2Δ` to n, which moves the texel's world point `2Δ/3` along the view ray (x, y and z each grow by `2Δ/3`), so its pixel stays put and §4.4 reconstructs the bulged position. |
| Effects that must read on top (a sword swing over a ledge, hit sparks) | **`depthBias`** per sprite, or the `overlay` layer, which uses depth test but no depth write and draws after opaques. |
| Player hidden behind canopies or roofs | **Occlusion reveal:** pixels of sprites flagged `revealable` that are nearer than the focus entity, inside a radius around it, are dithered out (screen-door transparency). This keeps the G-buffer alpha binary. As built (M8.7): `Sprite::reveal` or the tile property `reveal`; the focus is the entity with `fx::RevealFocus`; a world-anchored 4 × 4 Bayer threshold removes `strength` of the pixels in the inner 60 % of the circle, fading out at its edge. |

### 4.7 Ties, snapping and the camera

- **Simulation** runs in floating point. **Extraction** interpolates between the previous and current fixed-step states, then snaps: `sx = round(x − y)` and `sy = round((x + y)/2 − z)`. Each screen coordinate is rounded as one value, never x, y and z separately, to avoid double-rounding mismatch. Nearness planes use the *snapped* foot pixel, so depth agrees with the pixels. Motion along a world axis therefore draws clean 2:1 pixel steps.
- **Foot ties:** uprights get a bias of `ε = 0.5` nearness units, so feet never z-fight the floor. Equal-nearness uprights draw in stable entity order, which keeps the output deterministic.
- **Camera modes:**
  - `pixel` (default): the camera snaps to whole framebuffer pixels. The scene is crisp and authentic. Scrolling moves in whole pixels, which is fine at 60 Hz with 3× or larger scaling.
  - `smooth`: renders a (W+2)×(H+2) framebuffer at `floor(cam)` and applies `frac(cam)` as an offset in the upscale pass. The world scrolls smoothly, but the followed sprite can wobble by up to half an art pixel relative to the screen. The trade-off is documented, not hidden.
- **Dither patterns are anchored to the world grid** (pixel + floor(cam)), so they never crawl when the camera scrolls.
- **The camera position is the projected world point at the view's centre** (pixel `⌊W/2⌋, ⌊H/2⌋`). When `integer-expand` grows the view, it grows around the followed hero instead of to the right and down.
- **Follow camera:** the scene's camera rig follows an entity with a **deadzone** (the focus moves freely inside a box around the view's centre, and the camera moves just enough to keep it there) and a **lookahead** (the focus leads the target along its projected direction of motion; the offset turns at a fixed rate and holds while the target stands still). The rig steps in the camera phase, so it is deterministic and replays. The renderer interpolates it with the frame's alpha like any transform (§9.2), and a teleport moves it without interpolating.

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
| **inkcpp** | `v0.1.12` | Ink dialogue runtime: story state, choices, tags, variable observers, external functions (D18) | Anything outside dialogue |
| **Ink / inklecate** | `v1.2.1` (authoring tool, Inky editor) | Compiles `.ink` to `.ink.json`; run by `obskur_cook ink`. The output is committed. | Runtime: the engine reads only the compiled JSON |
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
| inkcpp | `rpg/dialogue/` |
| Dear ImGui | `editor/`. Other modules expose debug data through plain structs that the editor draws. |
| nlohmann/json | `assets/` importers, `scene/` serialisation, `data/` record loading, `rpg/save/` |
| EnTT, GLM | Everywhere above `core/`. They are the engine's vocabulary types. |

Swapping a library therefore touches one module. Examples: an SDL_GPU backend touches only `gfx`/`render`, and FMOD instead of miniaudio touches only `audio`.

---

## 6. System overview

### 6.1 Layers

```
┌───────────────────────────────────────────────────────────────────────────────┐
│ GAME PROJECT    game.json · maps · sprites · data records · Ink · Lua scripts │
│                 · optional C++ game module                                    │
├───────────────────────────────────────────────────────────────────────────────┤
│ player / app    obskur_player · SDL main callbacks · Engine facade · loop     │
├───────────────────────────────────────────────────────────────────────────────┤
│ rpg             stats · items · combat · abilities · AI · nav · dialogue (Ink)│
│                 quests · world state · party · shops · saves · game flow      │
├───────────────────────────────────────────────────────────────────────────────┤
│ ui              widget tree · layout · focus navigation · themes · menus      │
├──────────────┬──────────────┬──────────────┬──────────────┬───────────────────┤
│ editor (dev) │ script (opt) │ audio        │ render       │                   │
│ Dear ImGui   │ Lua + sol2   │ miniaudio    │ passes, light│                   │
│              │              │              │ colour, UI   │                   │
│              │              │              ├──────────────┤                   │
│              │              │              │ gfx (GL 3.3) │ platform (SDL3)   │
├──────────────┴──────────────┴──────────────┴──────────────┴───────────────────┤
│ sim             scene · world/tilemap · physics (Box2D + z) · anim · particles │
│                 fx state · camera · environment · input actions · assets(CPU)  │
│                 data records · string tables                                   │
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
6. **`rpg` and `ui` are headless like `sim`.** They hold state and logic only; `render` draws UI and combat feedback through extraction, and `audio` plays their sounds through events. RPG rules (damage, stats, quests, saves) are therefore unit-testable and replayable in plain CI.
7. `rpg` does not depend on `script`. Lua and Ink reach the RPG framework through bindings in `script` and through `rpg/dialogue` external functions.
8. Game code uses the public headers under `include/obskur/`. Internals stay reachable but carry no stability promise.

### 6.3 CMake targets

| Target | Kind | Contains | Links |
|---|---|---|---|
| `obskur_core` | static | `core/` | glm |
| `obskur_sim` | static | `sim/` (`scene`, `world`, `physics`, `anim`, `particles`, `fx`, `input`), CPU-side `assets` (decode, import) | core, EnTT, Box2D, nlohmann_json, stb |
| `obskur_platform` | static | `platform/` | core, SDL3 |
| `obskur_render` | static | `gfx/`, `render/`, game UI drawing | core, sim (read-only headers), obskur_shader_preprocessor, glad |
| `obskur_shader_preprocessor` | static | `gfx/shader_preprocessor` only: `#include`, variant `#define`s, the `#version` preamble. No GL, so the headless tests link it | core |
| `obskur_audio` | static | `audio/` | core, sim, miniaudio |
| `obskur_ui` | static | `ui/` (widget tree, layout, focus, themes) | core, sim |
| `obskur_rpg` | static | `rpg/` (§15) | core, sim, ui, inkcpp |
| `obskur_script` | static, `OBSKUR_SCRIPTING` | `script/` (also binds `rpg` and `ui`) | core, sim, ui, rpg, lua, sol2 |
| `obskur_editor` | static, `OBSKUR_EDITOR` | `editor/` | everything above, imgui |
| `obskur_app` | static | `app/` without the entry point: the `Engine` class and the engine loop | all enabled targets |
| `obskur` | interface/facade | `obskur_app` plus the SDL main callbacks (`app/entry.cpp`) | obskur_app |
| `obskur_player` | executable | runs a game project folder (§16); with `OBSKUR_EDITOR` it is also the editor | obskur, plus an optional game module |
| `sandbox`, `demo_mN` | executables | demos per milestone | obskur |
| `obskur_tests`, `obskur_render_tests` | executables | doctest suites | sim, ui, rpg, obskur_shader_preprocessor / obskur_app (own `main`, no SDL main callbacks) |
| `obskur_cook`, `obskur_devart` | executables (tools) | asset helpers (Aseprite, Tiled project, Ink, string tables, validation, archive, packaging, `new` project template), placeholder-art generator | core, sim, rpg |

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
| `sim/data` | Record registry, `OBSKUR_RECORD` registration, JSON loading of `data/`, typed `Ref<T>`, validation, hot reload, string tables and locale switching |
| `ui` | Widget tree, layout (anchor, stack, grid), focus graph and gamepad navigation, themes (9-slices, fonts, colours, sounds), modal stack; drawn by `render` |
| `rpg/state` | World state (flags, variables, counters), persistent ids, per-map object deltas, world clock |
| `rpg/stats` | Attributes, derived stats, modifier stacks, levels and experience, status effects |
| `rpg/items` | Item records, inventories, equipment, currency, loot tables, pickups, shops |
| `rpg/combat` | Factions, hit and hurt boxes, damage pipeline, abilities, projectiles, combat feedback events |
| `rpg/ai` | Navigation grid, pathfinding, steering, perception, AI brains, spawners, encounters |
| `rpg/actors` | Player controller, interaction, NPCs and barks, schedules, party and followers |
| `rpg/dialogue` | Ink stories through inkcpp, world-state variable binding, external functions, line tags, dialogue sessions |
| `rpg/quests` | Quest records, stages and objectives, event-driven tracking, rewards, journal model |
| `rpg/flow` | Game flow (title, new game, pause, game over, credits), map transitions, cutscene control (input lock, letterbox), save slots and migrations |
| `script` | Lua state, sol2 bindings (engine, `ui`, `rpg`), script components, coroutine scheduler, hot reload |
| `editor` | ImGui docking layout and panels (§17) |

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

For native callers, `LoopDesc::fixedDt` must be finite and greater than
the 1 ns step tolerance. `maxFrameDt` must be finite and nonnegative.
Invalid fields fall back individually to the defaults above. A zero
frame clamp freezes accumulation. Negative or nonfinite speed pauses it.
A frame whose scaled duration overflows or whose step count would reach
the signed integer limit contributes no simulated time. Fractional time
already accumulated survives. Large representable speeds can still
produce expensive frames. For fast-forward under program control, prefer
explicit step counts. A manual clock ignores advances outside its unsigned
nanosecond range, including additions that would wrap.

`Engine::step(n)` advances exactly n fixed steps and renders once. Tests and replays use it.

**Threads:**
- The main thread runs SDL events, simulation, extraction and all GL calls.
- A worker pool decodes images and parses JSON for asset loading. GL uploads happen back on the main thread.
- Box2D can use the same pool through its task callbacks. Physics starts single-threaded and switches on once profiling justifies it.
- miniaudio mixes on its device thread. One producer calls
  [AudioEngine::send](../engine/src/audio/audio_engine.hpp) and the owning
  thread calls `pump` to apply queued commands. These can be the same thread.
  A full [SPSC queue](../engine/src/core/spsc_queue.hpp) leaves the item
  with its caller. The audio API takes commands by value and drops the
  rejected command, returns false and warns once until the next pump.

### 7.2 ECS conventions (EnTT)

- **Components are plain aggregate structs** with no behaviour. Each is registered once through a helper macro, for example `OBSKUR_COMPONENT(Transform, x, y, z)`. The macro registers the type and its fields with `entt::meta`. That single registration drives:
  1. JSON serialisation (prefabs, save games, editor presets);
  2. the ImGui inspector;
  3. applying Tiled custom properties to spawned entities;
  4. the Tiled project's custom-type export, so editor fields match engine components;
  5. Lua access to component fields.
- The macro is written after the struct, in the component's namespace (it declares functions found by argument-dependent lookup, so it works for game types in any namespace and needs no static initialisers that a linker could drop). Tag components without fields use `OBSKUR_TAG_COMPONENT(Tag)`. `registerComponent<T>()` performs the registration; the scene registers the core components when it is created.
- **Systems are free functions** `void(SystemContext&)`, registered into phases. `SystemContext` exposes the registry, fixed dt, input, events, physics, assets and random numbers.
- **Structural changes during iteration:** destruction is deferred through a `PendingDestroy` tag, which a cleanup system processes at the end of each phase. Adding components of the iterated types is avoided inside views.
- **Lifecycle signals** (`on_construct` / `on_destroy`) create and destroy external resources such as Box2D bodies, audio voices and script instances.
- **Hierarchy:** an `Attach { parent, offset }` component covers held items and lamps on carts. There is no general scene graph.

**Core components:** `Transform{x,y,z}` (plus a hidden previous copy for interpolation) · `Sprite` · `Animator` · `Body` · `Trigger` · `Light` · `Occluder` · `ShadowCaster` · `Emitter` · `AudioSource` · `Facing` · `Attach` · `Name` · `Script` · `PersistentId` · tag components.

**RPG components** (§15): `Stats` · `StatusEffects` · `Inventory` · `Equipment` · `Faction` · `Hurtbox` · `Health` · `AbilitySet` · `Projectile` · `NavAgent` · `Brain` · `Perception` · `Interactable` · `Npc` · `PartyMember` · `Follower` · `Spawner` · `Pickup` · `Warp`.

### 7.3 Scheduler phases (fixed step, in order)

`input → script → ai → gameplay → physics → postPhysics → combat → animation → fx → camera → ui → audio`

- `ai` runs perception, brains and path requests, and writes desired velocities and ability requests.
- `combat` runs after the vertical solver, so hit tests use final positions and z-spans of this step. It resolves hits, applies damage and status effects, and queues feedback events.
- `ui` updates focus and widget state from input actions; menus that pause the world set the world's time scale, not the UI's.

Within a phase, systems run in registration order. `entt::organizer` can later derive a parallel schedule from declared read and write sets, once profiling justifies parallelism. Extraction runs once per displayed frame, not per step.

### 7.4 Events

Events go through `entt::dispatcher`. Producers call `enqueue`, and the loop calls `update()` at the end of each phase, delivering in emission order. This keeps delivery deterministic and reentrancy safe. Main sources:
- physics: contacts, trigger enter and exit, landed;
- animation: frame events such as `footstep`;
- scenes: enter and exit;
- assets: reloaded.

### 7.5 Scenes, prefabs, environment

- **`Scene`** owns an `entt::registry`, a `TileMap`, a Box2D world, a `Camera`, an `Environment` and its systems. Lifecycle: `load()` (asynchronous asset group) → `enter()` → (`pause` / `resume`) → `exit()`.
- **`SceneStack`** holds overlay scenes such as pause menus or dialogue above a frozen world. Transitions include fade and a pixel dither-dissolve that uses the Bayer pattern. As built (M9.6): the overlays are the Engine's `ui::UiStack` screens; one with `pausesWorld` stops the scene's fixed steps while the UI, UI tweens and transitions go on. `Engine::transition` fades or Bayer-dithers to a colour and back, or dither-dissolves from a snapshot, and runs its midpoint (the scene switch) on a fixed step while the view is covered. Tiled `Spawn` objects are named spawn points (`Engine::placeAtSpawn`). `Scene::tweens()` eases reflected component fields through meta.
- **Prefabs** are JSON component bundles, applied through meta reflection, with optional C++ factory hooks. Tiled objects reference prefabs by class name. A prefab is `{"components": {"Sprite": {"pivot": [8, 23]}, "Body": {"radius": 4}, …}}`: numbers, booleans, arrays for vectors, enum names (`registerEnum`), `#rrggbb` / `#aarrggbb` colours and strings; a string given to an asset id field is a path relative to the prefab (`.png` an image, `.json` a sprite sheet). Overrides are merged into the values before any component is added, so construction hooks (bodies, triggers) see the final fields.
- **`Environment`** holds per-scene atmosphere: time of day, sun, ambient sky and ground colours, fog, wind, weather, grading LUTs and palette. Zones (§10.5) can override and blend it.
- **Save games** are game-state saves (D19, §15.11). EnTT snapshots (meta-serialised components) plus a Box2D world snapshot (`b2World` snapshot API, Box2D 3.2) remain for in-session quicksaves, tests and replays.
- **Persistent ids:** every Tiled object carries a `PersistentId` (map id + Tiled object id), and runtime-spawned entities that must persist get one from the world state. Per-map deltas in the world state are keyed by these ids (§15.1).

### 7.6 Input

SDL3 devices (keyboard, mouse, `SDL_Gamepad`) feed an **action map**: named buttons (`jump`, `interact`) and 2D axes (`move`) with rebindable sources, dead zones and repeat. Axes are in screen space (up is −y) with length at most 1; the player-control system turns them into world directions (§4.1). Bindings are stored as JSON in the preference path (`bindings.json`, next to `settings.json` with the bus volumes, scale mode, fullscreen and vsync); the Engine loads both at start and `saveSettings` writes them. **Rebinding** works on slots, an action or one direction of an axis (`move.up`): each slot keeps one keyboard-or-mouse control and one gamepad control, and binding a control another slot uses swaps the two (menu actions such as `confirm` and `cancel` are outside the check and share controls freely). The stock options screen (`pushOptionsScreen`) offers the volumes, the video settings and the slots, with a prompt that takes the next key or button pressed (`Input::lastPressed`). Edges are latched per fixed step, so a tap between steps is never lost. **Recordings** keep the latched input of every fixed step (each action's down, pressed and released bits, each axis and the mouse, as JSON with runs of equal steps stored once); `Engine::playRecording` feeds them to the scene instead of the devices, so a replay reproduces the run and stays valid when bindings change. Replay checks compare a state hash (step count, RNG, transforms, body motion, camera) and the frame hash (§18.2). Mouse-to-world picking walks the CPU-side render list (§9.12), with no GPU readback stall.

---

## 8. Physics: Box2D for xy, an engine layer for height

Box2D simulates a flat 2D world. ObskurEngine has heights. The design keeps Box2D in charge of everything it does well (contacts, sliding, pushing, sensors, casts) and adds z on top.

### 8.1 Bodies and units

- `b2SetLengthUnitsPerMeter(16)` is called once at start-up, so Box2D works in world units (§4.1) with its tolerances scaled correctly. World gravity is `(0, 0)`, because gravity acts on z, which Box2D never sees.
- **Engine `Body` component:** a Box2D body id; a footprint shape (circle, capsule, box or polygon in xy, anchored at the foot point); `z`, `vz`, `height`, `stepUp`; a ledge policy; `onGround` and `groundZ`.
- Characters are dynamic bodies with rotation locked and velocity set each step from gameplay. They slide along walls and push crates naturally. If player feel needs it, Box2D's mover API (`b2World_CollideMover` + `b2SolvePlanes`) is the kinematic alternative.
- **Static geometry:**
  - Terrain walls are two-sided segment shapes generated per chunk from height contours: every cell edge where the surfaces differ, measured every 4 units so ramp sides step with their slope, with collinear pieces of equal span merged. The map's boundary is a wall of unbounded height.
  - Object colliders come from Tiled per-tile and per-object collision shapes.
  - Every static shape carries a vertical span `[zBottom, zTop)` in a side table keyed by shape id.

### 8.2 Height-aware contacts (the key mechanism)

Shapes on z-aware bodies enable pre-solve events. The world's `b2PreSolveCallbackFcn` runs **every step for every touching contact** of awake dynamic bodies. It sets `manifold->pointCount = 0` to disable a contact (verified in the Box2D 3.2 headers). The rule, for a body at `z` with `height` and `stepUp` against a span `[zb, zt)`:

```
blocks = (zt > z + stepUp) && (zb < z + height)                    // solid in the body's vertical extent
       || (isLedge && ledgePolicy == Block && onGround             // standing on top, edge guarded
           && zt − zb > stepUp && z >= zt − stepUp)                //   (a drop it could not step down)
```

A span is a ledge when its top is a floor edge: not the map boundary, and not where the lower side carries another floor at the top's height (a bridge deck leaving a plateau), so guarded walkers can cross onto bridges. Two bodies collide only when their extents `[z, z + height)` overlap. The same rule answers Box2D's continuous-collision callback, so fast bodies are not stopped by walls they pass over.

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

1. **Ground query:** `groundZ = max(terrain surface at the foot point, tops of walkable static shapes under the footprint)`, considering only surfaces at or below `z + stepUp`. Terrain comes from the floor grids with ramp interpolation. Walkable tops come from a Box2D overlap query with a "walkable" category (from M4, when Tiled colliders arrive). Over a hole on every floor there is no ground and the body falls.
2. **Integrate:** a grounded body with `vz > 0` takes off (a jump). A grounded body snaps to the ground when it lies within `stepUp` above or below (step-up, and step-down snapping that keeps bodies on ramps and stairs); otherwise it has walked off a ledge and falls. Airborne: `vz −= g·dt; z += vz·dt` (g = 600 units/s²), landing when `z ≤ groundZ` with a `Landed` event.
3. **Sync:** Box2D body move events write `Transform.x/y`. The solver writes `Transform.z`.

### 8.4 Triggers and queries

- **Triggers:** Box2D sensor events give 2D overlaps. The engine keeps the overlap pairs and checks the z-span overlap every step, emitting 3D `TriggerEnter` and `TriggerExit` events. A character jumping over a pressure plate therefore does not trigger it. A `Trigger` component is a static sensor whose span `[bottom, top)` is relative to the entity's `Transform.z`; a body is inside while its extent `[z, z + height)` overlaps it. Pairs ended by destroying either entity are dropped without an exit event.
- **Queries for gameplay and AI:** ray casts, shape casts and overlap queries go through Box2D, with z filtering applied in the result callbacks: a ray at height z sees walls whose span contains z and bodies whose extent does; shape casts and overlaps take a `[zMin, zMax)` range. Sensors are never hit.
- **Shadows read physics:** an entity's blob shadow sits at `groundZ`. Jumping off a cliff shows the shadow on the ground far below, which is the strongest depth cue the isometric view has.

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

Extraction does the interpolation, snapping (§4.7), culling and animation-frame lookup. It sorts in frame-arena scratch memory (by layer, pipeline and entity id, so equal-nearness sprites keep stable entity order) and writes into the render list's persistent, grow-only storage and instance buffers, so nothing is allocated per frame.

### 9.3 The universal quad

Everything world-side is drawn as one instanced primitive: a **screen-aligned, texel-aligned rectangle with a nearness plane**.

```
struct QuadInstance {          // 48 bytes, tightly packed, one VBO with divisor 1
  int16_t  rect[4];            // screen x, y, w, h: integer pixels, camera-relative
  uint16_t uv[4];              // atlas texel x, y, w, h (+ flip bits)
  uint16_t page, animFrames;   // texture-array layer; tile animation frame count
  float    plane[3];           // a, b, c: n(sx, sy) = a·sx + b·sy + c
  uint32_t tint;               // RGBA8 multiplicative tint (0xFFFFFFFF = identity)
  uint32_t flags;              // surface kind · depth offset · unlit · cover sway · water ·
                               // reveal · bend · sway (render/quad.hpp)
  uint16_t animMs, glow;       // tile animation frame duration; emissive strength for bloom
  uint32_t palette;            // palette-cycle table · swap table (M8.6)
};
```

`rect` is integer-valued (`glVertexAttribIPointer`), so every texel lands exactly on a pixel. The vertex shader cannot break texel integrity because it never scales the rectangle.

### 9.4 Textures and materials

- **Atlas pages** are `2048×2048` layers of a `GL_TEXTURE_2D_ARRAY`. All sprites and tiles share a few array textures, so a whole frame takes about 10–20 draw calls.
- [Sprite sheet limits and atlas diagnostics](ATLAS_LIMITS.md) covers frame splitting, aligned equipment layers and per-page measurements.
- **Parallel material arrays** use an identical layout and the same UVs: albedo `RGBA8` · normal + depth-offset `RGBA8` · emissive + specular `RGBA8`. A normal texel of `(0, 0, 0)` means no normal map: the texel takes the analytic default below.
- A sprite without a normal map uses analytic defaults: billboards point `(0.42, 0.42, 0.8)` in world space (toward the camera and up), which reads well on characters; south faces point `(0, 1, 0)`, east faces `(1, 0, 0)` and flats `(0, 0, 1)`. This is configurable per sprite.
- **Packing** uses `stb_rect_pack` (skyline), uploads with `glTexSubImage3D`, and pads each region with a 1 px extrusion. Hot-reloaded images are re-packed into the same region when they fit.
- **Sampling** is always `GL_NEAREST`, without mipmaps.

### 9.5 Pipeline

All passes run at framebuffer resolution (W×H, default 240×135) unless noted.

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
 ├─ 8  Bloom           threshold → ½ → ¼ → ⅛ → upsample, banded + dithered, add → C
 ├─ 9  Grade           3D LUT (blend of two by time of day / zone) + vignette → C
 ├─10  Palette         nearest-palette 3D LUT + world-anchored Bayer dither → C8
 ├─11  Upscale         integer scale · letterbox or expand · smooth-camera offset → window
 ├─12  UI              independent interface target, clipped to the game view     → window
 └─13  Editor/Debug    Dear ImGui at native resolution (dev builds)                → window
```

The pipeline is a **list of pass objects with named inputs and outputs** (a minimal render graph; `render::Pipeline`, which refuses to run a list where an enabled pass reads a target no earlier enabled pass writes). Games can insert, replace or disable passes, for example adding a heat-haze distortion before pass 7. Disabled features cost nothing. In the editor, passes 11–12 can target an offscreen texture shown in an ImGui viewport.

### 9.6 G-buffer layout

| Target | Format | Contents |
|---|---|---|
| A | RGBA8 | albedo.rgb · a = material id (default, unlit, water, foliage, metal, …) |
| N | RGBA8 | world-space normal (encoded) · a = specular strength |
| E | RGBA8 | emissive.rgb · a = flags (receives shadows, receives AO) |
| Depth | `GL_DEPTH_COMPONENT24` texture | normalised nearness. World position is reconstructed from it (§4.4). |

Alpha is **binary**: texels with alpha < 0.5 are discarded, so the depth buffer stays exact. Real translucency goes to pass 6.

**Tangent-to-world normals** (each quad derives its basis from its nearness plane: screen up is one pixel up the surface, screen right one pixel right made orthogonal to it, toward-the-viewer their cross product; this gives the following): for billboards, screen right → `(1, −1, 0)/√2`, screen up → +z, toward viewer → `(1, 1, 0)/√2`. For south faces, screen right → +x, screen up → +z, toward viewer → +y; for east faces, screen right → −y, screen up → +z, toward viewer → +x. For flat surfaces, screen right → `(1, −1, 0)/√2`, screen up → `(−1, −1, 0)/√2`, toward viewer → +z. Sloped planes derive their basis from the nearness plane.

### 9.7 Lighting

- **Hemisphere ambient:** `mix(groundColour, skyColour, N.z·0.5 + 0.5)`. Texels of the `unlit` material (id 255, which the background is cleared to) take neutral light; so does every texel while the scene's environment is not `lit`. Cool ambient against warm key light produces the painterly hue shift for free.
- **Sun or moon:** azimuth and elevation come from time of day (east at 6, south at 12, west at 18, highest at noon; x east, y south). The term is `wrap(N·L)` (half-Lambert-style wrap is configurable) × cloud shadow × heightfield shadow. The moon stands opposite the sun and takes over as the key light while the sun is down (M7.3). A day cycle of keys (light colours, intensities, grade blend, vignette) is interpolated by the hour, and `dayMinutes` advances the clock with the simulation; environments load from JSON presets.
- **Point and spot lights:** world `(x, y, z)` with radius, colour, intensity, windowed smooth falloff, optional flicker curve, optional shadows. Each light is drawn as a screen quad. A sphere of radius r projects inside `[sx ± 1.415·r] × [sy ± 1.225·r]` (the lengths of `(1, −1, 0)` and `(½, ½, −1)`). Blending is additive into `L`. Per-light parameters live in a UBO.
- **Emissive** pixels skip lighting and feed bloom. Each sprite has an emissive strength, so one glowing object can outshine another.
- The `Light.falloff` coefficient controls the width of the pool inside its radius. For normalized distance x below 1, attenuation is `(1 − x⁴)² / (1 + falloff × x²)`. At and beyond the radius the light is zero. The default 8 preserves previous lighting. Choose 0 for broad fill or up to 64 for a tight spot. The renderer clamps values to this interval and substitutes 8 for non-finite values. Opaque surfaces and translucent instances use the same coefficient.
- Aseprite emitter slices accept `falloff=1.5 shadows=1`. The parser rejects out-of-range coefficients and accepts only `0` or `1` for shadows. Heightfield blocking requires Full or Soft quality. See the [courtyard lighting study](../art/courtyard/README.md#local-illumination-study).
- **Light sprites:** authored pixel-art light shapes (a pool under a glowing tree, a window's light on the ground) drawn additively into `L` as flat or billboard quads with a z-span. A light sprite only lights pixels whose reconstructed height lies inside its span, so a pool on the grass does not paint the wall behind it. They obey banding like every light. This is how emissive objects light their surroundings without a cluster of point lights. A light sprite is the `LightSprite` component: an image drawn like a sprite (flat or billboard) at the entity's foot, a colour and intensity, and a span `[z − below, z + above]` around the foot (±2 by default).
- **Emitter slices:** `light:*` slices in Aseprite (§13.2) spawn point lights at that position on the sprite, with colour and radius from the slice's user data (`color=#ffa040 radius=44 intensity=2.5`, also `flicker`, `flickerHz` and `height`), and move with the animation frames. The slice's pivot, relative to the frame's foot texel, places the light in the sprite's billboard plane. A torch sprite carries its own flame light.
- **Light banding** (painterly mode): the light intensity `I` (its largest channel) is quantised to `N` bands with a world-anchored Bayer offset, `L′ = L · q(I + bayer·Δ)/I`. The bands are even steps of perceived brightness (`I^(1/2.2)`), so dim light keeps as many steps as bright light. Quantising intensity rather than each channel avoids hue breaks. With `N = 0`, banding is off.
- **Specular:** a small Blinn term from the specular channel, also banded. It gives wet stone and metal their glints.
- **Light budget:** up to 128 visible lights. The sun and ambient are full-screen. Point-light cost is proportional to the light's screen area.

### 9.8 Shadows and grounding

These tiers can be combined per entity and per light:

| Tier | Technique | Used for |
|---|---|---|
| Contact / blob AO | A flat ellipse decal at `groundZ`, depth-tested, multiplied into S. The entity itself is nearer, so its own feet stay unshadowed. | Every character and prop. This is the grounding that isometric art depends on. |
| Silhouette | The sprite's alpha sheared onto the ground plane along the sun direction: an upright pixel at height h moves by `−h·(Lx, Ly)/Lz`. Drawn nearest-sampled into S. | Characters in sunlight (stylised, readable) |
| Heightfield | A world-space top-down `RG16F` map around the camera. R = maximum occluder top; G = 1 − minimum occluder bottom, so a single `GL_MAX` blend tracks both. Shading ray-marches 16–32 steps from the pixel's reconstructed 3D position toward the sun or light. The ray is blocked where `zMin ≤ rayZ ≤ zMax`. The start is jittered with Bayer, which gives **dithered penumbrae**. | Terrain, cliffs, trees and buildings for the sun and selected lights |

Blob shadows are the `BlobShadow` component (M6.1), silhouettes the `SilhouetteShadow` component (M6.2). A `shadows` pass before lighting clears S to 1 and draws discs into S.r and silhouettes into S.g with `GL_MIN` blending; both shade only pixels within 1.5 nearness units of the entity's ground plane, which keeps its feet, cliff faces and lower ground clear. The lighting pass multiplies the sun's term by S.g; the composite multiplies the light of lit texels by S.r before banding.

The heightfield is fed by chunk heights (re-rasterised only on change) and occluder footprints (trunk columns, canopy discs with a z-span) stamped each frame. Its limit is one z-span per texel, so overhangs are approximated (§23). It is 256 × 256 texels of 2 world units (M6.3), re-centred on the frame each frame; G stores −bottom so `GL_MAX` keeps both ends, and (−1000, −1000) is empty. Footprints are the `Occluder` component (disc or box, `[bottom, top]` above the foot). The sun march (M6.4) runs in the shadows pass and writes 0 into S.g where blocked: 24 steps of 4 units from 1.5 units off the surface along its normal, with a world-anchored Bayer 4 × 4 start; it is on while the scene is lit and `Environment::terrainShadows` is set. Lights opt in with `Light::shadows`: 16 jittered steps from the surface to the light, in the light shader.

### 9.9 Translucency

Translucent instances are rendered **forward** after compositing. They are depth-tested against the G-buffer depth without writing depth, and sorted far to near. Lighting is evaluated **per instance** in the vertex shader from the same light UBO: ambient, sun and the lights, at the world point seen at the instance's centre. Point and spot lights contribute their falloff without a Lambert term, since smoke passes light through rather than facing it. Smoke near a torch glows orange, and no deferred translucency machinery is needed. The pass blends premultiplied colour into C (linear), between the composite and the resolve; a sprite opts in with `Sprite::translucent`, and its art's alpha is used as is.

### 9.10 Atmosphere

- **Height fog:** low-lying mist with density as a function of `(zFog − z)` from the reconstructed height, coloured by the environment. A cheap noise scroll gives drift. As built (M7.4), the `atmosphere` pass blends `fogMax·(1 − e^(−density·(zFog − z)))` of the fog colour over C, thinned by drifting value noise and quantised to `fogBands` steps with the world-anchored Bayer dither. The fog colour is lit by the sky and the key light, so it dims at night. The background is never fogged, and an unlit scene is left as drawn.
- **Cloud shadows:** a tiling noise texture is sampled where the sun ray through the pixel hits the cloud layer, `P.xy + (zCloud − P.z)·L.xy/L.z`, and scrolled by the wind. It runs inside the sun term. As built (M7.4), the noise is procedural: value noise from an integer hash with a 256-cell period, identical on every GPU. Cloud edges are dithered. The wind (`windX`, `windY`) and simulation time set the drift, so frames are reproducible. Translucent instances do not take cloud shadows yet.
- **Light shafts:** authored shaft entities, which are translucent gradient quads with dithered alpha and animated noise, flagged so they fade with the sun. Screen-space god rays are extension E6.
- **Light shafts** as built (M7.5): the `LightShaft` component, added into C after the fog. It is hidden by surfaces in front of its vertical plane and banded with the world-anchored dither.
- **Backdrop layers:** parallax screen-space layers drawn at maximum depth, such as sky or a void below floating islands. As built (M7.5), the `Backdrop` component is drawn into the G-buffer after the geometry, with depth test less-or-equal and no depth writes. It counts as unlit background, so the lighting, fog and shafts leave it alone except where a shaft passes over it.
- **Weather:** rain, snow, fog banks and falling leaves via particles, plus surface response. Wetness darkens albedo and raises specular, and puddles reflect, through the water material.
- **Weather** as built (M8.4): the environment's `rain`, `snow` and `leaves` drive three built-in ambient emitters whose pools live in the scene, so they never touch entities or the state hash. They fill the view from `weatherHeight` above the ground. `wetness` darkens upward-facing albedo by up to 40 % in the composite and adds a banded specular glint from the sun and point lights, divided by the albedo so it shows in the light's own colour. Fog banks are the height fog (M7.4); puddle reflections come with water (M8.5).

### 9.11 Colour pipeline

- **Authoring space:** sRGB texels uploaded as `GL_RGBA8` (not `GL_SRGB8_ALPHA8`). Lighting runs in linear space (exact piecewise sRGB decode in the shader, encode at composite). At neutral light the round trip through `RGBA16F` is exact, which preserves invariant 3. A golden test enforces it.
- **Grading:** 32³ 3D LUTs (`GL_TEXTURE_3D`), authored as standard `1024×32` PNG strips. Two LUTs blend by the time-of-day or zone weight.
- **Vignette:** darkening (or tinting) toward the frame edges, quantised to a few bands with a world-anchored Bayer offset so it reads as pixel art. Colour and strength come from the environment and zones; off by default. In the engine (M7.2) grading and the vignette run in the resolve, on the colour rounded to 8-bit sRGB, before palette mode: LUTs are sampled with exact trilinear interpolation (texelFetch), so an identity LUT is bit-exact.
- **Pixel bloom:** the upsampled bloom is quantised to bands and dithered on the world grid before it is added, so halos are drawn in steps like hand-painted glow rather than smooth gradients. As built (M7.6), the source is the emissive buffer times each sprite's emissive strength, which is carried in E's alpha. Sunlit surfaces never bloom, only authored glow. It is thresholded, taken down to ½, ¼ and ⅛ size and back up with texelFetch bilinear taps, then banded in perceived brightness and added into C before the resolve. So grading, the vignette and palette mode all apply to the halo too.
- **Palette mode:** a 64³ nearest-colour LUT in **OKLab** (perceptual), built on the GPU when a palette loads (≤256 colours; `.hex` or `.gpl`). It renders slice by slice into the 3D texture via `glFramebufferTextureLayer`. An ordered Bayer offset, anchored to the world, is applied before the lookup, so gradients produced by lighting become hand-dithered-looking pixel ramps. This makes invariant 4 hold. In the engine (M7.1) the lookup happens in the resolve, on the sRGB-encoded colour: the offset is ±dither/2 sRGB codes (default 24) from a 4 × 4 Bayer matrix indexed by projected world pixels, and the LUT cell is the rounded colour × 63. The debug views bypass it.
- **Palette cycling:** a sprite flags a cycle table. Up to 16 key colours per table are matched exactly and replaced by time-animated sequences. Used for water, lava and waterfalls.
- **Palette swaps:** key-colour remapping per entity, for team colours and damage flashes.
- **Palette cycling and swaps** as built (M8.6): the scene holds up to 15 cycle tables and 255 swap tables. Sprites name them with `cycle` and `swap`, tiles with the Tiled property `cycle`, and the quad carries both in its `palette` word. The quad shader matches exact 8-bit codes before the tint, cycles on the simulation clock, then swaps.

### 9.12 Output, picking and debug views

- **Scale modes:**
  - `integer-letterbox` (exact);
  - `integer-expand` (default): keep the integer scale and grow W×H to fill the window, so a larger window shows more world;
  - `fit`: non-integer, with a sharp-bilinear shader as the least-bad fallback.
  
  Scale is computed from `SDL_GetWindowSizeInPixels`, so high-DPI displays get true device pixels.
- **The game UI** has a [separate target and scale](#independent-interface-scale-m231). It never receives the smooth-camera offset and stays pixel-locked to the screen.
- **Picking** runs on the CPU. The render list is walked nearest-first, testing the rectangle and the texel alpha from a per-page CPU alpha bitmask. There is no GPU readback stall.
- **Debug buffer views** (editor): albedo · normals · nearness · reconstructed height · light · emissive (M5.8); shadow mask · heightfield · overdraw join with their features. A `debug view` pass before the resolve writes the chosen view over C, so its codes reach the target exactly. Per-pass GPU timings come from `GL_TIME_ELAPSED` queries, read three frames later so they never stall. Passes can be switched off from the panel unless that leaves a later pass reading a target nothing writes.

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
 ├─ tileLayers[]                   ← visual tiles: grid + surface (flat, south, east or billboard) + floor
 ├─ objects[]                      ← prefab instances {prefab, x, y, z, properties}
 ├─ colliders[]                    ← extra collision polygons with z-spans
 └─ zones[]                        ← polygons with environment and audio overrides
```

The height grid is the **single source of truth** for rendering, physics and the shadow heightfield. Cliff faces and terrain collision walls are generated from height differences, so collision and visuals cannot disagree.

### 10.2 Terrain to geometry

For each cell at level `h` (with `z = h·L`):

1. **Top surface:** the cell's visual tiles are drawn as flat diamond quads at height z.
2. **South face:** if the south neighbour `(cx, cy+1)` is lower (level `h′ < h`), a south-facing upright at `y = (cy+1)·T` spanning `z ∈ [h′·L, h·L)`.
3. **East face:** if the east neighbour `(cx+1, cy)` is lower, an east-facing upright at `x = (cx+1)·T` over the same z range.
4. Both faces use cliff tiles chosen by left, middle and right edge rules along that face (from the neighbours along the edge), unless the artist painted the face manually (§13.1). A cell can show both faces at an outer corner.
5. **Ramps and stairs:** planar quads with general nearness planes (§4.3) and their own art.
6. **Hidden edges:** north and west edges produce no geometry. Their outlines are part of the top tiles, as isometric artists draw them.

### 10.3 Terrain painting and autotiling

For a fixed composition, paint the first **Ground** layer by hand or with Tiled Wang sets. Those tiles override generated flat tops. For a regenerating surface, paint **Height** tiles with an integer `terrain` property (0–255) and leave Ground empty where the engine should choose a tile. Generated choices never write back to the map. The runtime evaluates the following tileset `style` entries on load and when rebuilding terrain.

- `top:0` supplies the fallback for terrain 0. Multiple tiles with the same rule form a pool. Each has an optional integer `topWeight` from 1 to 65535. Invalid weights warn and fall back to 1. A stable hash of the cell coordinates, floor and optional `game.json` field `terrainSeed` (unsigned 32-bit, default 0) selects from the pool in tile order. Unweighted projects with the default seed keep their original choices.
- `blend:0/1/2/0` supplies a grass top where worn path lies east, assuming grass 0 and path 1. The fields are source terrain, target terrain, required edge mask and required corner mask, all decimal. The edge bits are N=1, E=2, S=4, W=8. The corner bits are NE=1, SE=2, SW=4, NW=8. A corner counts only if neither adjoining edge meets that target. For example, `blend:0/1/3/4` asks for north and east edges plus an isolated southwest corner. Malformed or impossible rules warn and are skipped.
- Only full cells at equal elevation on the same floor connect. The rule requiring the most matching bits wins, with ties going to the first rule in tileset order. Exact duplicates use the same weighted selection as ordinary tops. A top can blend toward one terrain per cell. Mixed borders need art that works with that priority. Manual Ground tiles keep the underlying terrain for neighbour queries.
- A live edit resamples the map within one cell of the edit, rebuilding whole affected chunk buffers including the diagonally adjacent chunk when appropriate. Rebuilding from scratch gives the same result regardless of chunk size. Tiled shows the painted source tiles. Use the player for the generated result.

The [meadow example](../tests/fixtures/meadow) contains all 46 nonempty patterns for each of grass to worn path, worn path to stone, and stone to moss. In `meadow.tmj`, paint tile GID 2 on Height at (32,32) to exercise all four chunks. The marked stone on Ground at (33,32) stays put. The [render test](../tests/render/terrain_test.cpp) centres the camera on that junction. Run `make_meadow.py` with Pillow only to regenerate the original fixture, as it replaces the example map and tiles.

For **cliff faces**, a cliff tile's `style` entry `southCliff:<edge>/<row>/<terrain>` (or `eastCliff:`) makes it a rule for face rows at that edge (`left`, `middle`, `right`, `single` or `any`), row (`top`, `middle`, `bottom`, `single` or `any`, counted down from the cell's surface) and terrain type of the cell (a number or `any`). Tiles with the same conditions are variants, picked per cell and level. More specific rules win; the plain `southCliff:<edge>` tiles are the fallback.

### 10.4 Chunks

The map is split into 32×32-cell chunks. Each chunk owns **static instance buffers** (tops, faces, decorations), built once and rebuilt only when the map is edited or hot-reloaded. Animated tiles, taken from Tiled tile animations, animate in the shader from time and per-instance frame data, so no CPU rebuild is needed. Chunks outside the camera window (plus a margin) are culled. Streaming chunks for very large worlds is extension E8.

### 10.5 Zones

Zones are polygons carrying overrides: ambient colours, fog, LUT, music, ambience, reverb and weather. Overlapping zones blend by priority with a fade distance, so walking into a cave gradually changes light, sound and grading.

As built (M8.8, `sim/scene/zones.hpp`): a zone's environment overrides are a preset (any `Environment` field by name). Its weight at a point rises with a smoothstep from 0 on its edge to 1 at `fade` world units inside. Zones apply lowest priority first: each blends the environment so far toward itself (the environment so far with its overrides) by its weight. Numbers interpolate, colours mix in linear light, booleans switch at half weight and names (LUTs) as soon as the weight is positive, so a zone fades its own LUT in through `gradeLutB` and `gradeBlend`. The scene weighs zones at the followed entity's foot (or under the view's centre) at the start of every step and before every frame. `Scene::environment()` stays the base that presets, the day cycle and the debug panel change; rendering, weather and particles read `Scene::zonedEnvironment()`. The sound fields (ambience, music, muffle, reverb) are overrides like any other; `Scene::zonedMix(field)` also keeps each zone's weight for a name, so the ambience beds can crossfade instead of switching (M9.2).

### 10.6 Multiple floors

Bridges, balconies and multi-storey ruins are stacked `floors[]`. Each floor's cells can be holes. An upper-floor cell is a deck half a level thick: its edges toward holes of its floor become ledge walls spanning `[top − L/2, top)`, so bodies underneath pass and bodies on top are guarded. Physics picks the highest floor surface at or below `body.z + stepUp`. Rendering needs nothing special, because depth already handles a bridge over a river correctly.

---

## 11. Animation, particles, effects, audio

- **Sprite animation:** clips with per-frame durations, plus ping-pong, loop and once modes. **Directional sets** cover 4 or 8 directions with mirror rules (for example, west = east flipped). **Frame events** (`footstep`, `hitbox:on`) and **slices** (pivot, hitboxes, attach points) come from Aseprite.
- **Tweens:** property tweens on component fields through meta, with pixel-art-friendly easing. Snapping happens at extraction, so tweens stay smooth in simulation.
- **Particles:** CPU-simulated in struct-of-arrays pools (10k+). Each particle has a 3D position with gravity, drag, wind response and ground collision against `groundZ`. Particles are either single pixels or sprite frames, opaque (G-buffer, lit), translucent (forward) or emissive (unlit, feeding bloom, such as fireflies and embers), and keep texel integrity. Particles are visual state: each pool draws from its own random stream, never the scene's, and the state hash leaves them out (M8.1).
- **Ambient emitters:** emitters bound to the camera area rather than an entity, configured by the environment and zones: fireflies, pollen, dust motes, drifting leaves. They spawn in world space around the view, so they parallax correctly with height.
- **Ground cover:** a scattered detail layer (§13.1 `GroundCover`) of grass tufts, flowers and pebbles placed per cell from weighted sets with a deterministic seed, baked into the chunk buffers (§10.4) as billboards. It sways with the wind and **bends away from actors**: each frame the nearest actors' foot points go into a small UBO, and tufts within a radius add a whole-pixel row offset away from them.
- **Wind sway:** sprites flagged `sway` are sheared **per pixel row** in the fragment shader. The offset is `floor(wind(t, worldXY) · weight(row))` and the source is sampled within the padded atlas region. Foliage moves in whole-pixel row steps, so clusters keep their shape.
- **Water:** a material id plus animated tiles. Reflections mirror reflective sprites about the water plane (`z → 2·z_w − z`, which flips them below their base row on screen), with per-row ripple offsets, tint and fade.
- **Water** as built (M8.5): tiles with the Tiled property `water` write material id 1 into A. Sprites with `reflect` get a reflection quad in pass 5, which draws onto C only over water texels. Each pixel finds z_w from the depth there (within `reflectDepth` of the foot), so banks above the water and bridges reflect correctly. Rows ripple by whole pixels, the colour is tinted toward `waterColor`, lit at the foot and faded in eighths. Water glints under the sun and lamps like wet ground, with a tighter highlight. Swaying sprites reflect unswayed. Its normal ripples by up to `waterGlint` in two octaves of drifting, world-anchored noise sampled per world unit, so lamps glint off it in scattered pixels rather than one smooth highlight; it also adds `waterSky` of the sky light over its albedo, with sparse sparkles where a ripple tilts away from the view.
- **Audio (miniaudio):**
  - **Buses:** one `ma_engine` with sound groups as buses, `master ← {music, sfx, ambience, ui}`.
  - **Spatial sources:** positioned in world coordinates relative to a listener at the camera centre.
  - **Music:** streamed, crossfading on scene or zone change.
  - **Ambience:** zones crossfade looping beds.
  - **Indoors and underwater:** a low-pass filter on the ambience and sfx buses muffles them.
  - **Reverb:** a small Freeverb-style custom node per zone.
  - **Threading:** game code sends commands through a queue; miniaudio's thread never touches the registry.
- **Audio** as built (M9.1, `audio/`): `AudioEngine` wraps one `ma_engine` with the four buses as sound groups. The game sends commands through a lock-free SPSC queue, and `pump()` applies them on the main thread, the only code that calls miniaudio. Voices decode `SoundFile` bytes (read through the VFS like every asset) with miniaudio's decoders. Spatial voices live in screen-aligned audio space (x − y across, (x + y)/2 down, z up), heard from a listener at the camera's focus facing up the screen, and fade linearly from `minDistance` to `maxDistance`. `AudioSystem` turns the `AudioSource` components into voices every frame. Without an output device (`--mute`, hidden windows) everything runs but nothing is mixed, and tests mix frames themselves with `render()`.
- **Soundscape** as built (M9.2, `audio/soundscape.hpp`): the environment carries `ambience`, `ambienceVolume`, `music`, `musicVolume`, `musicFade`, `muffle`, `reverb`, `reverbRoom` and `reverbDamping`. Every frame the `Soundscape` reads `Scene::zonedMix("ambience")` and plays each named bed at its zone weight, eased so it never jumps; it crossfades music to the strongest zoned track over `musicFade` seconds. The sfx and ambience buses run through a low-pass node (cutoff 20 kHz at muffle 0, 600 Hz at 1, for indoors) and a Freeverb node (8 combs and 4 allpasses per channel) whose wet mix is `reverb`; music and UI stay dry.

### Animation graphs and timeline

For an actor driven by native gameplay, include `sim/anim/graph.hpp` and add a
`GraphPlayer` alongside its `Animator` and `Sprite`. Use a loaded sheet and keep
its asset handle alive. This example uses the tags from
[`hero.json`](../tests/fixtures/aseprite/hero.json).

```cpp
using namespace obskur::anim;
std::string error;
auto player = GraphPlayer::create(
    sheet,
    {{"rest", "idle"}, {"move", "walk"}, {"strike", "attack", Direction::E}},
    {{"rest", "move", "go"}, {"move", "rest", "stop"},
     {"rest", "strike", "swing", 2}, {"move", "strike", "swing", 2},
     {"strike", "move", "go", 1, 10, 18}, {"strike", "rest", ""}},
    error);
if (player) {
    auto& graph = registry.emplace<GraphPlayer>(actor, *player);
    graph.request("go");
}
```

Check `error` when creation fails. The first state is initial. Copy the
fresh player to reuse the same immutable definition. Each actor has its
own current state, pending input and frame clock. The graph controls clip
selection while attached. Set `Animator::direction` to turn. Other systems
that call `Animator::play` directly should keep their original animator
until their inputs are mapped to signals. Graphs are runtime components
and require reattachment after loading a scene or save.

Each edge names a source, destination and signal. The optional priority
defaults to zero. A request returns true if a matching edge is open.
In the example, `go` can interrupt `strike` after 10 through 17 completed
animation steps. The start is inclusive and the end exclusive. Closed
requests expire immediately. All eligible requests compete for one
transition at the next advancing Animation phase. Higher priority wins
and earlier declarations break ties. A self-transition restarts the clip.
Pausing, zero speed and hitstop freeze the clock and retain the winning
request. Speed changes scale frame time. Each unpaused fixed update still
counts as one step for the interruption window.

The sheet defines play order and repeats. Zero repeats loop indefinitely.
A finite clip holds its last frame. An empty signal competes automatically
on the step after completion and is invalid on a looping source. Entering
a new state leaves already queued markers intact. Only frames actually
entered emit events, including frame zero. The hitbox system closes any
swing opened by the outgoing state's marker before the next collision
query. A separate manual swing retains its own lifetime.

Direction selection uses the sheet's exact tag, mirror, diagonal neighbours
(horizontal first) and bare tag in that order. On a miss, the same search
uses the state's fallback facing, south by default. The fallback must
resolve. Every facing must agree on play length, per-position durations,
ordered events and repeat count. Turns preserve the cursor. An incompatible
asset reload freezes advancement until compatible timing returns or the
graph is rebuilt.

In a dev build, press **F1**, open **Entities** and **Inspector**, and select
an animated actor. **Animation timeline** follows the current tag, including
mirroring. Pick a specific tag to scrub the unmirrored source with **Position**.
Each row gives the start time within one cycle, sheet frame, duration and
markers. Graph actors also show the current state, step and outgoing
windows. Scrubbing reads the albedo sheet and never plays events. Large
frames use a sampled preview. The [automated traces](../tests/unit/sim/anim/graph_test.cpp)
exercise the five states with the hero sheet and synthetic reaction tags.


### Motion and events on fixed ticks

An `AnimationState` can carry an ordered marker track. The example uses
the fixture's looping `idle` art so all the timing comes from the track.

```cpp
using namespace obskur::anim;
AnimationState lunge{
    "lunge", "idle", Direction::S,
    {{0, "footstep", 4.f}, {0, "hitbox:on"}, {1, "sound:blade", 4.f},
     {2, "hitbox:off", 4.f}, {3, "", 4.f}, {4, "", 4.f}, {5, "cast:pulse"}}};
```

- **Clock.** Entry is tick zero. Each advancing fixed step visits the next
  tick even if several sheet frames play during that step. Hitstop and
  paused playback freeze both markers and buffered input. A track runs
  once per entry unless its positive `period` repeats it on a looping
  clip. Periods count ticks independently of the sheet clock. All
  markers must be inside the period. A transition cancels future markers.
  The Inspector shows the active state’s track above the sheet timeline.
- **Events.** Sheet events are queued first. Tick events follow in authored
  order on the same `AnimationEvent` channel. The event frame identifies
  the visible frame relative to the tag. A game can map `footstep` and
  `sound:blade` to its own sounds or noise system. These are cue names
  and do not load or play audio on their own. Keep an event on one clock.
  Repeated names within a tick, duplicate travel and unbalanced or
  zero-length swing windows fail graph creation.
- **Movement.** The third field is signed distance in world units along
  the actor's screen facing at the marker, converted to a unit vector
  on the ground. Physics precedes Animation. The next physics step
  consumes the distance as a one-step Box2D velocity override. Zero
  requests a hold. Omitting travel keeps normal steering. The body's
  stored input velocity stays intact. A wall may shorten or deflect
  the move. No unused distance carries forward. A dynamic body is needed.
- **Casting.** With an AbilitySystem, `cast:pulse` requests the known
  ability `pulse` on the next Gameplay phase. Payloads use record timing
  and must have an empty clip so the graph retains control. Normal cost,
  cooldown, busy and eligibility checks apply. The marker does not reserve
  mana or guarantee a successful cast. Author damage that requires payment
  as an ability effect. Independent swing markers and movement do not
  depend on the cast succeeding.
- **Input.** Call `graph.buffer("attack", 3)` to try the signal over the
  next three advancing steps, including the first. Only the latest valid
  buffered signal is kept. It competes with direct requests by priority
  and declaration order and expires on transition. An immediate
  `request` still checks the current window only.

The [replay test](../tests/unit/sim/anim/motion_test.cpp) records a mouse
press and drives the real fixed-step loop with a manual clock at 30, 60
and 144 frames per second. It compares every position, resource and health
sample plus the tick of every damage, swing and cue, with and without a wall.
The test uses simulated frame scheduling and makes no GPU throughput claim.

### Character composition

Give the actor an `Animator`, a `Sprite` and `SpriteLayers`. Set the body
sheet on the animator. Item records supply the slot, layer path and
optional palette swap. A cloak uses `back`, armour uses `body`, hair uses
`head`, and the two hands use `weapon` and `offhand`. Hair and a helmet
can share an item sheet or replace one another in this setup. Use
`rpg::equip` and `unequip` with both the stat block and layers. The
character screen creates missing layers on equip. Portable saves store
item IDs and rebuild the outfit from the current item definitions.
They do not persist custom, non-equipment layers. Local playtest
checkpoints capture the whole layer stack.

Export each part on the same canvas and frame grid as the body. An
aligned PNG or sheet needs no attachment data. For a sword with its
own grip, add an `attach:hand` slice to both Aseprite files. Place the
body pivot for this slice on the palm and the sword pivot on the hilt.
Set the **sword slice's user data** to `weapon n=-3 ne=-3 nw=-3`.

- The first word selects the slot. Unrelated slices are ignored, including
  slices inherited from the body. Use only one matching slice per part.
  On each frame both points mirror with the art. The hand can move and
  the weapon can reach beyond the body's rectangle.
- Use lowercase direction suffixes and signed decimal orders from -127
  to 127. Omitted directions keep the slot order. The example moves
  the weapon behind the body when facing north, northeast or northwest.
  The body is at zero, before equal-order parts. Ties follow layer list
  order. All parts share the body's depth plane. Keep material depth maps
  consistent across overlapping art.
- In an editor build select the actor in **F1 → Inspector**. Follow the
  animator or select a tag and scrub **Position**. **Facing** and **Swap**
  preview alternatives without editing the actor. A nonzero item swap
  overrides the inherited palette. The unlit preview omits scene effects
  and palette cycling, with a 512 × 512 limit per source frame.
  Check the listed order and warnings. An invalid attachment skips the
  affected part and identifies the slot, file, frame and slice.

The [turn sheet](../tests/render/goldens/outfit.png) shows steel and
sword, gold with a shield, then the shield alone. The fixture uses the
standard four-direction art with diagonal fallback. The [render test](../tests/render/layers_test.cpp)
compares all 24 outfits and facings with the preview, including mirrored
grips. The [save test](../tests/render/slice_test.cpp) checks equipment
bonuses, preview pixels and rollback after an invalid slot assignment.

### On-foot movement

For a simple on-foot actor, set `PlayerControl.strideClip` to the looping
locomotion clip (for example `run` in the [Sedge preview](../art/actors/README.md)).
When the move axis returns to zero, the animator holds that clip's first frame
in the last direction without emitting events. Author a planted pose there.
The empty default leaves playback alone. Other clips, graphs and saddles
retain control of their own timing. Movement here means input, so pushing
against a wall can still animate a stride.

### Rider and mount

[Millrace](../games/river/prefabs/Rider.json) uses one player entity. Assign the
horse sheet to `Animator.sheet`, then add `"Saddle": {"rider":
"../sprites/mounted.json", "action": "interact"}`. Use `PlayerControl`
with `turnAnimator` for steering. The saddle drives the clips itself.
Do not put a `GraphPlayer` on this actor. The rider occupies the reserved
`saddle` sprite layer. Removing the component releases that layer.

- Draw the mount and rider on matching frame grids. Give each frame an
  `attach:saddle` slice and set the rider slice data to `saddle`.
  Move the mount socket during a stride or when the rider steps down.
  The same frame index, flip and depth plane place both parts. Only the
  mount runs an animation clock and emits events.
- Author directional `ride`, `dismount`, `beside` and `mount` tags on the
  mount. Both transitions play once. Millrace plays the three dismount
  frames in reverse to get back on. The four-frame ride has
  `1:stride_left 3:stride_right` events. At 60 Hz with 100 ms frames
  these fire on moving steps 6 and 18 of each 24-step cycle. Releasing
  the controls holds the last pose. Turning within that cycle preserves
  the stride phase. Listen to `AnimationEvent` to bind hoof sounds.
- While stopped, press the configured action or set `Saddle.toggle` for
  one tick. At the start and end of dismount, the first `beside` frame
  gives the landing offset from the two foot pivots and socket alignment.
  The mirrored offset swaps the world axes. The demo assumes Classic
  art at one pixel per world unit. It requires grounded feet, a surface
  within half a unit of the current level, overhead clearance, and a
  height-22 sweep using the actor radius and excluding the horse. A failed check
  holds or restores `ride` and sets `blocked`.
- A plain `Saddle` keeps the pair stationary in the beside pose. With
  [`PersonalMount`](PROJECT_RUNTIME.md#personal-mounts), the player takes
  the landing position and switches to the foot sheet. The reserved layer
  detaches. A derived sprite stays at the original foot until remount or
  summon. The player prefab carries the identity and location through
  travel and saves. Editor checkpoints also keep transition progress.

[Unit checks](../tests/unit/sim/anim/saddle_test.cpp) exercise both
mirrored landings, interruptions and blocked release. The
[depth comparison](../tests/render/segment_test.cpp) walks both parts
through the same fence and arch samples as a single reference quad.
The [pose sheet](../tests/render/goldens/saddle.png) shows all directions.


---

## 12. Game UI

The game UI renders to a separate pixel grid. It has:
- **bitmap fonts** (BMFont/AngelCode or grid fonts with kerning tables) with colour and wave markup;
- **9-slice panels**, icons and bars;
- a **typewriter text reveal** with per-character events for dialogue blips.

The UI is unlit, optionally palette-quantised, and anchored with layout helpers (anchor, margin, stack). Dear ImGui is never used here: its look, scaling and input model are wrong for pixel-art UI.

**Widget toolkit (`ui`, D20).** On top of the primitives sits a small retained toolkit:
- **Widgets:** panel, label (rich text), image, button, toggle, slider, list, grid (inventories), tabs, scroll view, text entry (save names, rebinding prompts), tooltip, modal.
- **Layout:** anchor, margin, stack and grid, in whole pixels only.
- **Focus:** an explicit focus graph with automatic spatial neighbours, so every menu works with gamepad, keyboard and mouse. Focus wraps, remembers the last item per screen, and plays theme sounds.
- **Themes:** JSON themes name 9-slices, fonts, colours and sounds, so a game restyles every menu in one file.
- **Screens and a modal stack:** screens are pushed and popped (pause → inventory → item detail). A screen can pause the world.
- **Built from C++ or Lua.** The RPG framework ships stock screens (§15.12) built with this toolkit; games restyle or replace them.

### Independent interface scale (M23.1)

Choose **Options → Video → Interface size**. Closing Options saves two integers in the `video` section of `settings.json`. Existing files use Auto and zero margin.

- **UI scale** (`uiScale`) sets device pixels per UI pixel. Auto (0) inherits the project viewport, including fractional Fit. Choose 1 for fine artwork or an integer up to 8 for larger bitmap text and controls. The engine reduces the effective scale to keep 320 × 180 available where possible and raises it on very large displays to cap the target at 4096 per side. The saved preference survives a smaller window.
- **Edge margin** (`uiSafeInset`) reserves 0–32 UI pixels per edge. Each axis keeps at least 240 × 135 worth of space where available. Extremely small windows can still clip fixed-size screens.

Place custom controls inside `Engine::uiSafeArea()` in UI pixels. The stock menus, dialogue, bars and minimap use that rectangle. Use `uiLayout()` for the whole target, including the margin. The overlay clips to the visible game. The stack remeasures on resize without advancing the simulation or firing callbacks. Games that fill the persistent `ui()` draw list should rebuild it when the bounds change. `interfaceFont()` tries the locale font, the theme font and finally the stock bitmap font. Supply higher-resolution images through `uiTexture()` and draw them at their native UI size.

For pointer input pass the top-left device pixel to `windowToUi()`. It samples the pixel centre and returns no pick in bars, cropped cells or reserved margins. Use `worldLayout()` and the camera for gameplay aim. For a floating world label, project through `worldToWindow` and then `windowToTarget(uiLayout(), ...)` so the label follows the world through camera motion. The editor overlay keeps its own desktop scale.

The UI is headless (`obskur_ui`): widget state, layout and focus are unit-testable, and `render` draws the widget tree through extraction like everything else.

As built (M9.3): `ui::DrawList` is the extraction format, a list of textured quads (destination and source rectangles in whole pixels, a colour and a texture id) that the game or the toolkit fills; helpers add frames, icons, 9-slices, bars and text. Fonts are `ui::Font` (BMFont text or grid fonts with measured advances, with kerning); the engine ships a proportional 5×7 pixel font (`ui/pixel5x7.json`). `render::UiRenderer` draws the list into the UI target with integer texel fetches and premultiplied alpha, and the output pass lays it over the window at the interface scale with no smooth-camera shift. `Engine::ui()`, `uiTexture()`, `uiFont()` and `defaultUiFont()` are the API; palette quantisation of the UI is not built yet. Rich text (M9.4, `ui/rich_text.hpp`) parses colour, wave, icon and pause markup, wraps it to a width and draws it through the same list; `ui::Typewriter` reveals it at a rate with punctuation pauses and returns an event per revealed character for blips. The toolkit (M9.5, `ui/widgets.hpp`, `ui/screen.hpp`, `ui/theme.hpp`) extracts its widget tree into the same list; focus follows explicit neighbours or the nearest widget in the pressed direction, wrapping along rows and columns.

---

## 13. Content pipeline

### 13.1 Tiled conventions (isometric maps, JSON `.tmj` / `.tsj`)

Maps use Tiled's **isometric** orientation with `tilewidth = 2T` and `tileheight = T` (32×16 by default), which matches §4.2 exactly. Tiled stores object positions on isometric maps in tile-height units along both map axes, so the importer converts them to world units (×T/tileheight). Tile images are drawn in projection; taller tiles (cubes, walls) extend upward from the diamond, which Tiled supports through tileset tile offsets.


| Tiled element | Class / property | Engine meaning |
|---|---|---|
| Map | `levelHeight` (int, default 16), `environment` (file) | Elevation unit; default environment preset |
| Tile layer | class `Height`, property `floor` (default 0) | Painted with the `heights` tileset; each tile carries `level` (0–254) and `shape` (enum). This is the height grid. |
| Tile layer | class `Ground` / `Decor`, properties `floor`, `surface` (`flat`/`south`/`east`/`billboard`), `zOffset` | Visual tiles, placed on the cell's surface height from the Height layer. The first Ground layer overrides generated flat tops (§10.3). |
| Tile layer | class `CliffFace`, property `face` (`south`/`east`) | Optional hand-painted cliff faces; they override generated faces cell by cell |
| Tile layer | class `GroundCover`, property `set` (file) | Density painting: each painted cell scatters tufts, flowers and pebbles from the weighted set with a seed from the cell (§11) |
| Object layer | class `Segment` | Polylines become segment uprights (fences, walls) with a prefab for their art and collision (§4.6): each edge spawns the object's prefab with `SegmentProp.b` set to the edge, its foot on the edge's first point |
| Object layer | class `Entities` | Each object's class names a prefab. Custom properties override component fields via meta. A tile object's bottom-centre is the foot point. `z` defaults to the ground height. |
| Object layer | class `Collision` | Extra polygons, rectangles and ellipses with `zBottom` and `zTop` |
| Object layer | class `Zones` | Rectangles, ellipses and polygons with `priority` (int), `fade` (world units), an `environment` preset file applied first, and any environment field by name as an override (colours without alpha), including the sound fields (M9.2) |
| Object layer | class `Lights` | Point objects with `Light` component properties (plain names such as `radius` and `color`), `height` above the ground (16 by default) unless they have a `z` |
| Tileset tile | collision editor shapes, animation frames, `zTop`, `walkable`, `normalMap`, `emissiveMap` | Per-tile collision with spans, tile animation, material companions |
| Map | `displayName` (string key), `music`, `ambience`, `indoor` (bool), `encounters` (data id) | Map metadata for the RPG layer (§15.10) |
| Object (Entities) | class `Warp`: `targetMap`, `targetSpawn`, `transition` (`fade`, `dither`, `dissolve`, `none`) | Map transition trigger (an area; fires when a player walks in) |
| Object (Entities) | class `Spawn`: `location` (string key) | A placement point; with `location`, a fast-travel location |
| Object (Entities) | class `Spawn`: `name` | Named spawn point for warps and new games |
| Object (Entities) | class `Spawner`: `enemy` or `encounter` (data id), `count`, `respawn` (`never`, `reentry`, `time`), `respawnTime`, `leash`, `radius`, `level` | Enemy spawning (§15.7) |
| Object (Entities) | class `Npc`, `Chest`, `Pickup`, `Sign`, `Door` (prefabs with RPG properties such as `dialogue`, `loot`, `requiresFlag`) | Stock RPG prefabs; game prefabs work the same way |
| Every object | Tiled object id | Becomes the `PersistentId` within the map (§7.5) |

Properties that refer to game data (`enemy`, `item`, `loot`, `dialogue`, `quest`) are enums in the generated Tiled project, filled from the record ids in `data/` and the knot names in the Ink stories. A typo cannot be typed in Tiled, and `obskur_cook validate` catches the rest.

**Terrain style from tilesets.** The tiles the generated terrain uses (§10.3) are named by a `style` property on tileset tiles, several entries separated by spaces: `top:<terrain>` (a top variant of terrain type n; variants keep tile order), `southCliff:` / `eastCliff:` with `left`, `middle`, `right` or `single`, `ramp:N|E|S|W`, `stairs:N|S`, `rampSouthSide:E|W` and `rampEastSide:N|S`. Height tiles may carry `terrain` beside `level` and `shape`. Decor and ground tiles are placed as Tiled shows them: the image's bottom-left corner on the cell diamond's left x and bottom y, moved by the tileset offset (`(T − w/2, −T/2)` centres an image on the cell); a billboard stands on the ground point under its image's bottom centre, and per-tile collision shapes map from image pixels to the ground at the cell's height. Animated tiles are packed as frame strips (frames of one size; the first frame's duration is used for all). Entities objects spawn from `<prefab folder>/<class>.json`; object properties override component fields, either as a class property named after (or typed as) a component, or as `Component.field`. `Warp` and `Spawn` objects are not spawned: spawns are placement points (with an optional `location` for fast travel) and warps are areas that `Engine::travel` watches (M13.5); `Spawner` objects spawn through the stock prefab `prefabs/Spawner.json` (M13.4).

`obskur_cook tiled-project <file.tiled-project>` writes a Tiled project file whose custom property types (enums and classes) are generated from `entt::meta`: registered enums as string enums, components as classes with their fields and defaults, glm vectors as the classes `vec2`, `vec3` and `ivec2`, RGBA8 colours as colours, and asset fields as files (`--check` fails when the file is stale). Component fields in Tiled therefore always match the engine. Maps hot-reload: saving in Tiled reloads the running scene and keeps the camera.

### 13.2 Aseprite conventions

- **One `.aseprite` file per sprite.** Tags are animation clips, named `name_dir` (`walk_e`, `walk_n`, …) for directional sets.
- **Slices:** a slice named `pivot` sets the foot point (its pivot), `hit:*` slices are hitboxes, `attach:*` slices are attach points, and `light:*` slices are emitter lights (colour, radius and height in the slice's user data, §9.7).
- **Material layers** are named `@normal`, `@emissive` and `@depth`. The [material preview](../art/materials/README.md) also reserves `@occlusion`, `@roughness` and `@specular` for offline use. The remaining layers merge into albedo. Each is exported as its own sheet with the albedo's layout, next to it: `hero@normal.png`, `hero@emissive.png`, `hero@depth.png` (red = 128 + the depth offset Δ). Each is optional.
- **Directional sets** fall back by mirror rules (west = east flipped, and the diagonals likewise; configurable per sheet). A diagonal missing from a four-direction set uses its east or west part, then its north or south part.
- **Frame events** are written as tag user data (`3:footstep 7:footstep`, frames counted from the tag's first frame), or in a sidecar `hero.events.json` (`{"walk_e": "3:footstep"}`).
- **Export:** `obskur_cook aseprite` runs the Aseprite CLI (`-b --sheet --data --format json-array --list-tags --list-slices`, plus `--layer` or `--ignore-layer` per material channel). It produces PNG + JSON, which **are committed**, so CI and other developers never need Aseprite. `--check` re-exports into a temporary folder and compares with the committed files. Reading `.aseprite` files directly is extension E9.

### 13.3 Other assets

| Asset | Format | Runtime |
|---|---|---|
| Palettes | `.hex`, `.gpl` | Palette plus 64³ OKLab LUT |
| Grading | `1024×32` LUT strip PNG | 3D texture |
| Fonts | BMFont `.fnt` + PNG, or a grid PNG plus a JSON descriptor | Glyph atlas |
| Audio | `.ogg`, `.wav`, `.flac` | miniaudio sounds and streams |
| Prefabs, environments, input bindings | JSON | Meta-deserialised structs |
| Game data records (items, enemies, abilities, quests, …) | JSON under `data/` | Record registry (§15.2) |
| Dialogue | `.ink` source, committed `.ink.json` | inkcpp stories (§15.8) |
| String tables | CSV, one column per locale | Cooked per-locale JSON (§15.13) |
| UI themes | JSON + 9-slice PNGs + fonts | `ui` themes (§12) |
| Game manifest | `game.json` | Project settings (§16.1) |
| Shaders | `.glsl` with engine `#include` | GL programs (variants by `#define`) |

- **Asset manager:** typed `Handle<T>`, load groups per scene, reference counting, a magenta-checker placeholder on failure (logged, never fatal), asynchronous decoding on workers, and hot reload in development builds by polling file modification times.
- **Hot reload (development builds):** every `AssetDesc::pollSeconds` (0.5 s by default) the engine compares the modification times of each live asset's file and of the files its decode read (a map's tilesets and images, a sheet's image), and reloads the assets whose files changed, appeared or vanished; assets still decoding are checked after they finish. A reloaded image is re-packed into its atlas region in place. A reloaded map is applied again: its tiles are re-packed, the terrain and walls rebuilt and its entities respawned, those with the same `PersistentId` (except segment props) keeping their positions. A file `shaders/<name>` in the mounted folders overrides the built-in shader source of the same path and rebuilds the quad programs when it changes; on a compile error the running programs stay and the error is logged. Shipping builds never poll.
- **Virtual file system:** a loose `assets/` folder in development; a single packed archive for shipping (later milestone).
- **Placeholder art (`obskur_devart`):** the project has no artist yet, so this C++ tool generates tiles, cliffs, trees, rocks and a 4-direction character from a curated palette, together with analytic normal maps, as PNG + JSON. It exists to verify the engine and keep tests licence-free. It is not meant to represent the final art quality; real Aseprite art replaces it from M4. Its palette is pulled toward the target look's dusk (§1.3): terrain at about 72% brightness shifted 12% toward a dusk violet, skin and cloth at about 85%.

---

## 14. Scripting: Lua 5.4 + sol2

- **Role:** Lua is the game-logic language of game projects (D16). The `obskur_player` runtime is always built with `OBSKUR_SCRIPTING=ON`; the option exists so the engine core and its tests can build without Lua.
- **Scope:** level logic, triggers, quest scripts, cutscenes, custom AI states, boss phases, ability effects that data alone cannot express, and custom UI screens. Engine systems, physics, rendering and the stock RPG rules stay in C++.
- **`Script` component:** `{ path, instance table }`. Lifecycle callbacks are `on_spawn`, `on_update(dt)`, `on_trigger_enter(other)`, `on_interact(by)` and `on_destroy`. Callbacks run in the `script` phase.
- **Coroutines:** every callback runs as a coroutine. `wait(seconds)`, `wait_steps(n)`, `wait_until(fn)`, `say(text [, seconds])` (waits for `confirm` without seconds) and `move_to(entity, x, y [, speed])` yield; the host resumes each waiting coroutine once per fixed step with the step's dt, instances in entity order and coroutines in the order they started, so cutscenes read top to bottom and replay exactly. `start(fn, ...)` runs another coroutine for the same entity; `on_destroy` cannot wait.
- **Handles:** an entity handle is a table `{id}` with a shared metatable: methods (`valid`, `has`, `get`, `set`, `position`, `set_position`, `teleport`, `name`, `destroy`) and, for any other key naming a component the entity has, a proxy whose fields read and write through meta (`self.Transform.x = 5`). Scripts may keep their own fields on a handle. Vectors read as arrays (`{x, y}`); write the whole field.
- **Curated API:** entity handles; component access through meta (`self.Transform.x`); spawn and destroy; events; scene changes; input actions; audio; random numbers. RPG modules: `world` (flags and variables), `party`, `inventory`, `quests`, `dialogue`, `combat`, `ui`, `cutscene` (camera moves, letterbox, fades, actor movement along nav paths). `math.random` is replaced by the engine's seeded generator to keep determinism.
- **Sandboxing:** only `base`, `coroutine`, `string`, `table`, `math` and `utf8` are opened. No `io`, `os`, `package` or `debug`; `dofile`, `loadfile` and `string.dump` are removed and `load` accepts text chunks only. `print` writes to the engine log. Every chunk and callback runs under an instruction budget (50 million by default), so a runaway loop raises an error instead of freezing the game.
- **Instances:** each `Script` gets its own environment table that falls back to the shared globals, so two entities running the same file keep separate state. A script whose chunk or callback fails is logged once and switched off.
- **Hot reload:** a changed script runs its chunk again in the instance's own environment, so state kept as `x = x or 0` survives and the new functions take over at their next call; `on_reload(self)` follows. Coroutines already waiting finish in the old code. A broken edit is logged and the running version stays. The Console panel's Lua line runs expressions (printing their values) and statements, which may wait.
- **RPG state from Lua:** `stats` (`has`, `get`, `base`, `current`, `set_base`, `set_current`, `damage`, `heal`, `level`, `set_level`, `add_modifier(e, {stat, value, kind, source, duration})`, `remove_modifier`, `remove_source`), `inventory` (`add`, `fits`, `remove`, `count`, `has`, `purse`, `items`, `capacity`, `use` → used, raised events) and `abilities` (`use(e, id [, x, y, z])` → `"used"`, `"cooldown"`, `"cost"`, …, `knows`, `known`, `learn`, `forget`, `cooldown`, `current`). Each takes an entity handle first and gives nil when the entity lacks the component. `inventory.add`/`use` need `HostServices::items` and `abilities.use` needs `HostServices::abilities`; a game that makes those after start sets them through `ScriptHost::services()`. The host functions live in `script_api_rpg.cpp`.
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

## 15. RPG framework

The RPG framework (`obskur_rpg`, D15) is a set of headless modules on top of `sim`. Each module is data-driven through records (§15.2), observable through events (§7.4), scriptable from Lua (§14) and Ink (§15.8), inspectable in the editor (§17), and saved through the world state (§15.11). Games can use every module, a few of them, or replace one with their own systems.

### 15.1 World state and persistent ids

- **World state** is the single store of story progress: typed flags (`bool`), variables (`int`, `float`, `string`) and counters, named by dotted keys (`town.bridge_repaired`, `gold_found`). Writes emit `WorldStateChanged` events. Quests, dialogue conditions, spawners, doors and Lua all read and write this one store.
- **Persistent ids** (§7.5) identify map objects across loads. The world state keeps **per-map deltas** keyed by them: removed (picked up, killed for good), changed component fields (chest opened, door unlocked, NPC moved), and spawned-and-persistent entities. Loading a map applies its deltas after spawning from Tiled. As built (M11.3): `rpg::WorldState` in `obskur_rpg`, owned by the Engine (`Engine::world()`); values are `bool`, 64-bit integers, doubles and strings (`add` counts integers); listeners receive `WorldStateChanged{key, before, after}` and a write of the same value is no change. `removeForGood`, `setPersistentField` and `recordSpawn` write the deltas (keyed by `PersistentId::map`, the map path's hash); `Engine::loadMap` applies them. Lua: `world.flag/set_flag/get/set/add/time` and `e:remove_for_good()`.
- **World clock:** in-game time and day count, running across maps at a configurable rate, driving the environment time of day (§9.7) and NPC schedules (§15.5). Maps can pin their own time (dungeons, interiors).

World-state loads validate the clock, values and all map deltas before replacing
any of them. A rejected document leaves the prior state and listeners intact.
The format uses decimal 32-bit unsigned map and object IDs, nonnegative
play time and an optional hour from 0 through 24. Missing sections default
to empty. Integers and counters use signed 64-bit storage. Conversion of
floating values truncates toward zero and clamps at either limit. A runtime
NaN reads as zero. Adding past either limit saturates there and sends no
change event if the stored value is unchanged.

### 15.2 Game data records

- **Records** are plain structs registered with `OBSKUR_RECORD(Item, id, name, icon, …)`, like components (§7.2). The registration drives JSON loading, the database editor, Tiled enums, Lua access and validation.
- **Files:** `data/<type>/*.json`, any number of records per file. Ids are stable strings (`item.iron_sword`). References are typed: `Ref<Item>`, `Ref<Ability>`. Records may inherit from a parent record (`"base": "enemy.slime"`) and override fields. A file is a JSON object from ids to records (`{"item.iron_sword": {"name": "Iron sword", "price": 30}}`); a record type's folder is given when it is registered (`records.registerType<Item>("items")`). A field named `id` receives the record's id. `Records::find<T>(id)` and `get(ref)` return the loaded record; pointers stay valid until the next load.
- **Built-in record types:** `Item`, `EquipSlot`, `Stat`, `StatusEffect`, `Ability`, `Projectile`, `Enemy`, `LootTable`, `Faction`, `Brain`, `Quest`, `Npc`, `Shop`, `Party` (start party), `LevelCurve`, `Element`, `Encounter`. Games register their own types the same way.
- **Validation** runs on load in development builds and in `obskur_cook validate` (§16.3): schema errors, dangling references, duplicate ids, missing assets and missing string keys. Errors point to file and line.
- **Hot reload:** saving a record file in the editor or a text editor updates live instances where safe (stats, item text, loot tables) and logs what needs a map reload.

### 15.3 Stats, levels and status effects

- **Attributes and derived stats** are records, not code: a derived stat has a formula over attributes (`maxHp = 20 + 5·vit + 2·level`). Formulas are a small, deterministic expression language compiled once at load; no Lua runs per stat evaluation.
- **Modifier stack:** each stat has flat, additive-percent and multiplicative modifiers with a source (item, status, ability, aura) and an optional duration. Values are cached and recomputed only when a modifier changes.
- **Levels:** experience curves are `LevelCurve` records; level-ups raise attributes per class or per actor record and can grant abilities.
- **Status effects:** records with duration, tick interval, stacking rule (refresh, stack, ignore), stat modifiers, damage or healing over time, flags (stunned, silenced, rooted), immunities, and visual hooks (tint, palette swap, particle emitter, icon).
- `Health` and resources (mana, stamina) are stats with a current value; reaching zero emits `Died`.
- **As built (M12.1):** records `StatDef` (`stats/`), `LevelCurve` (`levels/`) and `ActorClass` (`classes/`); a stat's fixed value is the field `value`, since `base` names a parent record. The `Stats` component holds a `StatBlock`; a modifier's duration is in seconds and its `source` is a free string (`item:…`, `status:…`) that `removeSource` clears. Health is any stat with `resource` and `deathAtZero`; the `stats` system sends `Died{entity, stat}`. Experience past the max level is dropped.
- **As built (M12.2):** status effects are `StatusEffectDef` records (`statuses/`); list fields (`modifiers`, `flags`, `tags`, `immunities`) are strings, separated by commas or spaces. Status modifiers use the source `status:<id>`. The status system only reports visual hooks (`StatusEffects::visuals`); the presentation applies them. Add the status system before the stats system so a deadly tick sends `Died` in the same step.

### 15.4 Items, inventory and equipment

- **Items** are records: name and description keys, icon, category, stack size, value, use effect (heal, apply status, teach ability, run Lua), and for equipment the slot, stat modifiers, granted abilities and visual layer.
- **Inventories** are components with slot lists and stacking rules. The party shares one inventory by default; containers (chests, shops, stash) use the same component.
- **Currency** is an item category with unlimited stacks.
- **As built (M12.4):** records `ItemDef` (`items/`) and `LootTableDef` (`loot/`) with string mini-languages for `use` (`heal hp 30; status regen`), `modifiers` (as status effects) and loot `entries` (`potion w3 x1-2 L1-10, table:gems w1, nothing w2`). `Inventory` is a component and a value type; `ItemSystems(scene, library, world)` runs chests and pickups. A collector is an entity with an `Inventory` and a `PlayerController`. Chests that a game wants remembered need a `PersistentId` (every Tiled object has one); their `opened` field goes through `WorldState::setPersistentField`.
- **Loot tables** are records with weighted entries, nested tables, guaranteed drops and level ranges, rolled with the seeded generator.
- **Pickups** are entities with a `Pickup` component: physical drops that pop with a small 3D arc, magnetise to the player and respect height.
- **Equipment visuals:** a character sprite can have **layers** (body, armour, weapon, hair) that share one animation timeline and the same frame and pivot, drawn as separate quads at the same depth with a stable sub-order. Palette swaps (§9.11) recolour variants without new art.
- **As built (M12.5):** `SpriteLayers` on the entity (a list, not a fixed set); layer sheets have the body sheet's layout and their own `@depth`/`@normal` (a copy of the body's keeps them at its depth). Draw order within an entity: layers of negative order, the body, then the rest (by order, then list order). A layer's `swap` overrides the sprite's, otherwise the sprite's swap (a damage flash) covers every layer. `ItemDef` gained `layer`, `swap` and `abilities`.

### 15.5 Interaction, NPCs and shops

- **Interaction:** `Interactable{kind, range, facingRequired, prompt}`. The player controller picks the best candidate in front of the player within reach and at a compatible height, shows a prompt in the HUD, and emits `Interacted`. Doors, signs, chests, levers, NPCs and save points are stock prefabs on top of it; Lua `on_interact` handles the rest.
- **As built (M12.3):** `rpg::PlayerController` (speed, jumpSpeed, `jumpBuffer` 0.12 s, `coyoteTime` 0.1 s) replaces the M3.8 `PlayerControl` for games; `obskur_player` uses whichever the player has. `Interactable{kind, prompt, range, heightTolerance, facingRequired, enabled}`: the pick takes targets within range, whose span `[z, z + Body height]` is within `heightTolerance` of the actor's, and (when required) within 60° of the facing; the score is distance × (2 − cos angle) + ¼ of the height difference, ties to the lower entity. The controller keeps the pick as `focus`, the HUD shows "<interact key>  <prompt>" at the bottom, and `interact` sends `Interacted{actor, target, kind}`, which scripts get as `on_interact(self, actor)` in the next step. Statuses flags `stunned` (no input at all) and `rooted` (no moving or jumping) hold it. Stock prefabs in the engine's assets: `Door` (`Door.map`, `Door.spawn`: another map, or a spawn in this one without a reload), `Sign` (`Sign.text` said for 3 s) and `Lever` (`Lever.on`, `Lever.flag`, a world flag it follows; emits the event `lever`). Lua gained `scene.spawn_point(name)`, and `e:teleport` now moves a body's physics position too.
- **NPCs:** `Npc` records give a name key, portrait set, Ink knot to start, bark lines and an optional **schedule**: a list of (time window, location, activity) entries that move the NPC between spawn points as the world clock advances, using navigation (§15.7). Schedules are optional per NPC.
- **Barks:** short floating lines above an entity (pixel-font bubbles), triggered by proximity, combat or Lua.
- **Shops** are records with stock (item refs, quantities, restock rules), price multipliers and the conditions under which items appear. The stock shop screen handles buying, selling and comparing equipment.

### 15.6 Combat (real-time)

- **Factions** are records with relationships (hostile, neutral, friendly). Hits apply only between hostile factions unless an ability allows friendly fire.
- **Hit and hurt boxes:** Aseprite `hit:*` slices per frame become hitboxes while that frame shows; a `hurt` slice (or the body shape) is the hurtbox. Both carry z-spans from the sprite's height. Overlap tests use Box2D shape queries with the same z filter as triggers (§8.4), so a slash cannot hit an enemy on the cliff above.
- **As built (M12.6):** the hurtbox is the target's Box2D body (a `hurt` slice is not read yet), so the overlap query and the z filter are the physics world's (`overlapPolygon`). A slice's depth comes from `Attacker::depth` (12 units by default). Neutral targets are spared like friendly ones unless the swing has friendly fire. `Hit` events are sent in the Combat phase, after physics, in entity order.
- **Attacks** are **abilities** (records): cost, cooldown, required state, animation clip, and per-phase timing (startup, active, recovery) driven by frame events. An ability's effects are a list: hitbox damage, spawn projectile, dash, apply status, area effect, summon, play effect, call Lua. Enemy and player abilities use the same records.
- **Damage pipeline:** attacker stats → ability power → element → defender resistances and defence → critical roll → final damage, all through data formulas. Result events (`Damaged`, `Healed`, `Died`, `Blocked`, `Dodged`) drive feedback and quests.
- **Movement in combat:** knockback is a Box2D impulse plus an optional z pop; dodge rolls grant invulnerability frames; stagger and poise thresholds interrupt abilities.
- **Projectiles** move in 3D, respect height, collide with terrain faces, hurtboxes and props (physics bodies without a hurtbox, which stop them like a wall: `ProjectileLanded::prop` names the one hit), can arc (thrown bombs), pierce or bounce, and cast blob shadows (§9.8).
- **Feel:** hitstop through a per-entity local time scale, screen shake on the camera, a white hit flash through a material flag, damage numbers in the UI target, and audio cues by event. All feedback is deterministic and replays identically.
- **As built (M12.7–M12.8):** the damage formula reads `attack`, `defence`, `power`, `resist`, `level` and `targetLevel` (§15.3 formulas); results round half up and a crit is rolled only when the attacker has a chance. Projectiles are not Box2D bodies: they integrate in 3D against the tile map's tops and faces and test hurtboxes as a sphere against the body's radius and z-span. `Blocked` and `Healed` are not sent yet.

#### Action timing (M22.1)

A guard and its two follow-ups can share the existing ability records in `data/abilities/`.

```json
{
  "guard": {"effects":"parry", "startup":0.1, "active":0.05, "recovery":0.3,
            "parryStagger":0.25, "combo":"strike, sidestep"},
  "strike": {"effects":"hitbox", "clip":"slash", "cost":"stamina 5"},
  "sidestep": {"effects":"dodge dash", "inputAim":"evade", "clip":"run",
               "dashSpeed":132, "dashTime":0.16, "startup":0, "active":0.3, "recovery":0.13},
  "roll": {"effects":"dodge dash", "inputAim":"move", "clip":"roll",
           "dashSpeed":150, "dashTime":0.24, "startup":0.05, "active":0.2, "recovery":0.32}
}
```

- Use seconds for anticipation (`startup`), the active window and recovery. A clip with an ordered pair of `ability:active` and `ability:recovery` markers drives the first two transitions. Recovery uses its recorded duration. Incomplete pairs fall back to record timing. The example assumes a stamina resource and a slash animation with hit slices.
- Contact during the active window counts, including the opening tick and excluding the closing tick. The combat listener checks the window when it receives the hit, before queued damage runs. A dodge avoids the hit. A parry also emits `Parried` and staggers a live attacker for the configured duration without shortening a longer stagger. Use zero for a block without stagger. Either effect covers all incoming `Hit` events, including ranged attacks. Neither moves the actor. Existing dash motion and its `iframes` are separate.
- During recovery, a known ability listed in `combo` can replace the current action. Normal availability, resource and cooldown checks run before the transition. For an immediate interrupt, list the permitted replacements in `cancelInto` on the action being interrupted. For example, `"cancelInto": "dodge"` on a thrust lets the player evade during startup, active frames or recovery. A rejected request leaves the current action intact. A resource may appear only once per cost.
- `AbilitySystem::cancel` ends a running action, closes the swing and defense, and discards queued markers. Stagger, stun, death and replacement of the action clip interrupt the action. Already paid costs and cooldowns stand. Launched projectiles and damage already dealt persist.

To change how a game dodges, add the chosen record to `Abilities.known` and bind the action with `dodge sidestep` or `dodge roll`. Supply the clip on the project's sprite sheet. These are example records. Ashbell uses a forward dodge with the existing run cycle and allows it to interrupt either weapon. Remove `dash` and its movement fields for stationary defense, or remove `dodge` for movement without protection. Dash speed is in world units per second and duration in seconds. Both must be positive. Travel uses the body's collision response, including the final partial step. Interrupting a guard closes the window while an already launched dash finishes like other committed effects.

The optional `inputAim` applies to player bindings. Scripts and AI retain the explicit world point accepted by `AbilitySystem::use`.

| Value | Binding behavior |
| --- | --- |
| `facing` (default) | Use the actor's current facing. |
| `pose` | Dash along the visible eight-way animation direction sampled before releasing the previous action. Fall back to the controller facing when there is no animator. |
| `move` | Dash along the movement axis sampled on press, or forward at rest. |
| `evade` | Same as `move`, with a backstep at rest that preserves facing. |
| `cursor` | Aim a projectile through the cursor at launch height. Arcs target the caster's floor height. |

The engine records the cursor ray at zero elevation in the optional `ground` field, with a pointer flag on the corresponding keyboard or mouse press. It accounts for the presented camera, window density, art scale and letterboxing. At elevation `z`, add `z` to both ground coordinates. The world point stays fixed through the wind-up, so strafing changes the release direction. A gamepad, a cursor outside the viewport or at the launch point, and older recordings without a ray all use facing. Replays use the recorded point even when the playback resolution or camera shake settings differ.

#### Enemy intent (M22.2)

When a brain starts an offensive ability, `AttackIntent` records the selected target, aim point, brain, origin and attack shape. The ground indicator is drawn in world coordinates through the stock UI, including when the RPG status bars are disabled. Wind-up uses a dashed outline. Active attacks use a continuous outline. Recovery clears it. A positive startup or an animation wind-up is necessary to show advance warning.

- Area attacks keep the center and radius recorded at commitment. The warning includes the intended target's body radius. Moving the target's feet beyond the ring avoids contact. Touching the boundary counts as a hit. Every potential victim uses its own body radius and must overlap the area vertically. The area releases once on entry to the active phase.
- Melee and projectile attacks mark the aim point and direction. Their actual contacts depend on animated slices and projectile flight. The line does not predict bounces. In F1, open RPG tools → Combat for the target, action, boss phase and dimensions. Enable **Boxes, sight and paths** to see the raw area above and below its center, projectile radii and active melee slices.
- The AI checks sight and target identity again before release. Losing either interrupts startup. Stun, stagger, death, leaving the attack state or switching brains also closes an active swing. A second check runs before the stock hitbox pass to catch phase switches made after physics. Committed costs, damage already delivered and shots already launched persist.

#### Combat effects preview (M22.3)

With an editor build, press F1, open Entities and Inspector, and select an actor with a loaded animation. In **Animation timeline**, choose a tag and frame, then expand **Combat effects**.

1. Pick Impact and select Pivot or an `attach:*` slice on the frame. Mirrored poses reflect the socket, including in an outfit preview. A missing attachment pauses playback. Select another socket or a frame that contains it.
2. Set the direction in screen space, tint, reach in source pixels, duration in 60 Hz ticks and particle count. Scrub **Effect tick** to sample one cast without advancing the actor. **Cast** starts another burst. Set **Emitter cap** to two and press Cast three times before either burst ends. The third request is refused.
3. **Pause** keeps the current pixels and releases all emitters. **Skip** clears the pixels too. Collapsing the preview or closing F1 releases its emitters. New casts start at tick zero.
4. Enter a name such as `brass_hit` and choose **Save effect**. Change the tint and choose **Load effect** to restore the saved version. The panel displays the full path under `effects/` in the game's preference directory. Saving the same name replaces that preset. A missing or invalid file leaves the last valid settings intact.

The version 1 JSON file stores one effect, including its attachment and limits. Code can reuse it through `rpg::loadEffect`, `EffectSequence::configure` and `cast`. Advance the sequence at 60 Hz and read the resulting pixels relative to the attachment. A sequence permits 1–8 concurrent emitters, 4–32 samples per emitter and a duration of 6–120 ticks. Impact, casting and death use separate seeded particle pools. Weapon trails sample a rotating arc. Decals use a ground ellipse behind the actor. This is an unlit art preview. It does not bind a preset to a gameplay event or simulate scene collisions, lighting or camera effects.

#### Combat feedback (M22.4)

Open **Options → Video → Combat feedback** in a project with the stock options screen. Closing Options saves the `combat` group in `settings.json`. Old files use the defaults.

| Control | Default | Effect |
| --- | --- | --- |
| Reduce motion | Off | Keep the view steady during camera shake. Following and gameplay movement continue. |
| Hit flash | 100% | Blend the sprite and its equipment towards white. Zero retains the original colours, even during an existing flash. |
| Impact sounds | On | Play a short contact sound or a lower double pulse when the followed actor takes damage. A critical strike adds a metallic ring. |
| Vibration | Off | Pulse the last actively used gamepad when the actor the camera follows takes damage. Critical hits use a stronger pulse. |

Damage numbers for the followed actor use a dark backing with gold side marks for hits dealt and a coral minus for hits taken. The marks remain visible at zero flash. A simultaneous exchange plays one contact cue per tick, prioritizing injury.

Hit-stop holds the attacker and target on the same ticks for every configuration. It governs movement and action windows. Only the presentation reads these preferences. Turning vibration off or losing window focus stops the pulse. Unsupported pads can play without rumble. A hidden window only sends pulses to virtual pads.

[Enemy intent](#enemy-intent-m222) keeps the dashed wind-up and solid attack markers at every setting. A descending sweep signals melee, a rising tone signals a projectile and a repeated low pulse signals an area. Each new attack plays its warning once, with simultaneous sounds of the same kind combined per tick. The Effects and Master volume sliders still apply. If audio is muted or unavailable, follow the shape and timing of the ground markers.

The five original mono WAV files live in [assets/combat](../assets/combat). Regenerate them with `python assets/combat/make_cues.py` or supply project overrides at the same paths. The [encounter tests](../tests/render/combat_feedback_test.cpp) exercise the device-free mixer and an SDL virtual controller. Speaker balance and physical vibration strength need a hardware check.

#### Training encounters (M22.5)

[Asset and input guide for Ashbell Training](../games/belfry/README.md). In a project with `titleScreen: true`, set `training: true` in `game.json` to offer **Retry fight** from pause, defeat and victory. The stock flow disables autosave and removes the slot menus. Retry restores the initial party, map and random state from the in-memory new-game snapshot. Options and bindings persist. Training follows the normal fixed-step loop and does not reset the application's clock. Existing manifests default to regular game flow.

On a `PlayerController` actor, the optional `CombatStride` component selects a directional animation (default `run`). It holds frame zero at rest and hands playback to the current ability until it relinquishes the clip. Ordinary attacks use four cardinal facings. Targeted shots use the nearest of eight animation directions while the projectile travels along the exact aim vector. Stagger, death, knockback and hit-stop take priority. Leave the component off for a custom animation graph.

A projectile carries its owner's faction for damage filtering. Sight excludes projectiles when selecting the nearest target. Otherwise a shot moving past the shooter can steal the target and cancel a valid wind-up.

### 15.7 Enemies, AI and navigation

- **Navigation grid (D21):** built per floor from the height grid, shapes and colliders, at cell resolution with per-agent clearance and step-up height. Links connect ramps, stairs, floors and authored jump or drop links. Chunks rebuild their part on map edits and hot reload.
- **Pathfinding:** A* over the grid with string-pulling, a per-step request budget, and cached paths. Flow fields serve many agents heading to one target (a horde toward the player).
- **Steering:** agents follow paths through Box2D velocities with separation and simple avoidance. `Follower` uses breadcrumb trails of the leader.
- **Perception:** sight cones with line-of-sight rays that respect height and walls, hearing through noise events (footsteps, combat), memory of the last known position, and alert sharing within a faction.
- **Brains:** data-defined hierarchical state machines (`Brain` records). Stock states: idle, wander, patrol, guard, chase, attack (picks abilities by range and weights), strafe, flee, return home, dead. Custom states are Lua tables. Bosses use phases: per-phase brains switched by health thresholds or Lua.
- **Spawners and encounters:** spawners from Tiled spawn enemies or encounter tables, with leash ranges, respawn rules (never, on map re-entry, after time) recorded in the world state, and level scaling optional per encounter.
- **Rewards:** on `Died`, enemies drop loot tables and grant experience to the party.

### 15.8 Dialogue (Ink)

- **Stories:** `.ink` files authored in Inky, compiled by `obskur_cook ink` to committed `.ink.json` (D18), loaded through inkcpp.
- **World state binding:** Ink global variables named like world-state keys are observed both ways, so a quest flag set by Lua is visible in Ink and vice versa.
- **External functions** expose the framework to writers: `has_item`, `give_item`, `take_item`, `gold`, `start_quest`, `advance_quest`, `quest_stage`, `join_party`, `play_sfx`, `set_flag`.
- **Line tags** carry presentation: `#speaker:mira`, `#portrait:angry`, `#sfx:door`, `#id:town_mira_01` (localisation key, §15.13), `#auto` (no input), `#cutscene:bridge` (hand off to a Lua cutscene).
- **As built (M14.1):** `rpg::InkStory` (compiled once from `.ink.json` by inkcpp's compiler, in memory; knows its `VAR`s and `EXTERNAL`s) and `rpg::InkRunner` (one playthrough: `next()` lines with tags, `choices()`, `choose`, `jump`, `get`/`set`, `bind` for externals, `bindWorldState`). Ink names cannot hold dots, so `__` stands for `.`: Ink's `quest__stage` is the world key `quest.stage`. Values follow the Ink variable's type (numbers convert; Ink floats are single precision); lists are not mirrored. `obskur_cook ink` runs inklecate 1.2.1; the JSON is committed.
- **Sessions:** a dialogue session locks player input, points the camera, and drives the stock dialogue screen (box, portrait, name plate, typewriter with per-speaker blips, choice list). Story state is saved per story.
- **As built (M14.2):** `DialogueDirector` (app/dialogue.hpp, owned by the Engine) runs one session at a time; the screen being open is the input lock (the world keeps running). Stories are compiled once per path and cached. The camera follows the speaker and eases back to whatever it followed before. Tags: `#speaker:<npc id>`, `#portrait:<mood or path>`, `#sfx:<sound>`, `#auto`. `NpcDef` records (folder `npcs`) carry the name, portrait, blip, story, knot and `|`-separated barks; `Npc` components point at them. Saving story state per story is left to the save system (M15).

### 15.9 Quests

- **Quests** are records with stages; each stage lists objectives (collect N of item, defeat enemies, talk to NPC, reach area, interact, world-state condition, custom Lua) and rewards (items, gold, experience, flags).
- **Tracking** is event-driven: objectives subscribe to the events they count, so no per-step polling. Stage changes emit events that Ink, Lua and the HUD use.
- **Journal:** a model of active, completed and failed quests with descriptions by stage, a tracked-quest HUD line, and optional map markers.
- **As built (M14.3):** records `QuestDef` (stages in order) and `QuestStageDef` (`<quest>.<stage>`; objectives separated by `;`, rewards by `,`). `rpg::QuestTracker` keeps no state of its own: everything is world-state keys under `quest.<id>.` and `quests.tracked`, so saving, loading and Ink binding come for free. Objectives `collect` and `flag` are state-based (counted again on pickups and flag changes); the others count events. Map markers are not built yet. Events a handler sends during entt's dispatch must already have a queue (entt's dispatcher must not grow while it delivers), so the tracker and the dialogue director create theirs when they attach.

### 15.10 Maps, travel and the world

- **Map transitions.** Warps and Lua `scene.change(map, spawn)` check for
  an `Entities` object of class `Spawn` before replacing the map. A name
  must match exactly. An empty name selects the first marker. If there is
  no match, the current party, map and autosave stay in place. Immediate
  travel returns false. A fade checks at its midpoint and logs failure,
  so accepting the transition only means it was scheduled. Starting any
  transition still cancels a prepared request. Successful travel applies
  world deltas, places the party with followers and then autosaves if enabled.
  Direct `loadMap` remains available for scenes without party spawns.
- **Map metadata** (§13.1) names the map, sets music and ambience, and the indoor flag (§11).
- **World map and fast travel:** discovered locations are world-state flags; a stock fast-travel screen lists them. A dedicated overworld map is an ordinary map.
- **Minimap:** an optional low-resolution render of the height and terrain grid with markers, drawn in the UI target. As built (M13.7): `Engine::setMinimap` (`app/minimap.*`) draws the height grid as a small isometric picture, rebuilt when the map or a cell changes, centred on the player in the top-right corner, with player, party, enemy, boss and warp markers.

#### Preparing a destination

The [finite map experiment](WORLD_SCALE.md) led to a single optional
destination alongside the active map. Games can start work near a gate,
cancel when the player turns back and request a crossing when ready.
Existing Tiled warps and Lua travel keep their timing. In a native game
using the travel test fixtures, load the yard with `tiled/prefabs` as its
prefab folder, then use the following calls on the engine thread.

```cpp
// On approaching the exit, once
engine.prepareTravel("tiled/warp_b.tmj", "from_a");

// In the game's update
if (turnedBack) {
    engine.cancelPreparedTravel();
} else if (confirmed && engine.travelState() == obskur::Engine::TravelState::Ready) {
    engine.queuePreparedTravel();
}
```

- **Loading** starts with a Tiled handle. Frame updates collect worker
  results, check the spawn and request entity and segment prefabs. They
  stage reflected asset paths from those prefabs and Tiled overrides,
  including sound, image and animation files. The normal asset manager
  deduplicates loads. A zero-worker configuration still decodes inline.
- **Ready** leaves the current map running. Only the game can queue
  activation. Use an explicit gameplay decision for replays because worker
  completion can vary between runs. A queue request made too early returns
  false. Retain the player's intent if the game should wait.
- **Queued** holds all handles until the start of the next fixed step.
  Rendering without a step cannot commit. The regular travel path applies
  world deltas, places the party and honours autosave. The render thread
  handles uploads and clears released sprite slots. Scene creation, terrain
  packing, physics and script hooks remain on the main thread.
- **Idle** follows success or cancellation. Requesting a different map
  replaces the pending destination. Changing scenes, loading another map
  successfully or starting a transition drops the request. Preparation
  refuses an active transition or a separate map asset manager. Cancellation
  releases references. Jobs already running can finish, and slot generations
  prevent retired results from binding to a reused ID.
- **Failed** retains the old scene after a missing spawn, failed decode,
  invalidated dependency scan or unavailable sprite region. A new request
  retries. Inspect the log for the offending asset. This preflight covers
  authored map dependencies. Game scripts, dynamic encounter spawns, map
  music and persistent spawns still resolve at runtime. Atlas space remains
  allocated under the existing packing policy. There is no rollback of
  arbitrary gameplay code after activation.

#### Cross-region behaviour

`rpg::RouteGraph` indexes the named spawns and directed Warp exits of
each Tiled map. The key is its virtual path. Edges keep the source object
ID, resolved destination and spawn. Cook checks destinations after indexing
all maps and walks the graph from the project's start map. Reindexing a
map replaces its edges. The graph owns no map assets.

To give a single NPC a daily itinerary, add a record to `data/npcs`.

```json
{
  "ferryman": {
    "travelPrefab": "prefabs/Ferryman.json",
    "schedule": "6-18 maps/quay.tmj#pier work, 18-6 maps/inn.tmj#bed sleep"
  }
}
```

Give the prefab an `Npc` component and leave out party and player controls.
The record ID supplies `Npc.def`. Each row names a half-open range of
whole hours, a project-relative map and named Spawn, and an animation.
Cook requires exactly one stop for every hour, including across midnight.
The engine resolves the current stop on arrival and each hour. It uses a
matching map actor if present, removes duplicates and creates an actor
from the prefab if needed. The first prefab load can block. Recruitment
takes precedence over the schedule. NPCs without `travelPrefab` keep
their local schedules and walk between appointments as before.

Only the active map simulates physics, AI and map actors. Leaving it
discards transient paths, poses and local script execution. Persistent
changes return through world deltas. Party members travel with the leader.
Give each member a unique nonempty `PartyMember.key` so a matching
destination object cannot create a second companion.

The world clock continues on the active map. A daily shop checks its
shop and item IDs on first access after the restock interval. Several
missed days still refill only to the stock limit. A native game can call
`engine.quests().setDeadline("delivery", 2.5)` after starting a quest
and initializing the clock. This sets or replaces an absolute deadline in
world hours. The next unpaused world step at or past the deadline fails
the active quest once. Completion or failure clears the saved deadline.
The clock counts continuous crossings of midnight. If a game skips days
manually it must also advance `clock.day` consistently.

### 15.11 Saves

- **Contents (D19):** world state with per-map deltas, party roster and stats, inventories and equipment, quest states, Ink story states, current map, spawn or position, world clock, play time, and a thumbnail.
- **Format:** JSON (optionally compressed) with a `version` field. Each content-breaking release adds a migration function `vN → vN+1`. Unknown record ids (removed content) are reported and dropped, never fatal.
- **Slots:** numbered slots and an autosave in the preference path (`SDL_GetPrefPath`); save points, autosave on map change, and a quicksave in development. Writes go to a temporary file and are renamed, so a crash never corrupts a slot.
- **Tests:** save, load and continue must produce the same world state and, for an unchanged map, the same replay hashes as an uninterrupted run.

**As built (M14.6).** The v2 JSON document stores the world, RNG, map and party. Migration from v1 renames `actors` to `party`. Ink globals persist through their world keys. Save between conversations and cutscenes. A disk load rebuilds the scene from content, so live script stacks, animation frames and AI paths are transient. Slot previews are 32×18 PNG sidecars from the last rendered terrain and sprites. Development F5/F9 also saves the Box2D world and selected component pools in memory. An incompatible topology falls back to the portable save. This checkpoint does not rewind Lua coroutines.

#### Campaign saves

Select a character before starting or loading a game. The game supplies a
stable identifier and its own profile selector.

```cpp
if (engine.setSaveProfile("lys_2")) {
    engine.setScriptResume("watch.second");
    engine.saveSlot("slot1");
}
```

An empty profile keeps the original slot filenames. A named profile accepts
1–32 lowercase ASCII letters, digits, underscores or hyphens. It prefixes
slots and thumbnails with `profile-<id>-`. Changing profiles clears the
development quicksave. It leaves the current game running until the caller
starts or loads another one.

- **Recovery.** Each save uses an atomic file replacement. Before replacing
  a readable primary, the engine copies the previous generations to
  `.json.bak1` and `.json.bak2`, oldest first. Loading tries the primary,
  then both backups, and logs recovery. The save screen labels backup
  previews and omits the primary thumbnail for those previews. Loading
  never rewrites files. A failed migration or incompatible content leaves
  the original available for a later game build. Before rotating, the engine
  checks every file it would replace. A future version or a different
  profile in any of those files blocks the entire write. Unlabelled v1 and
  v2 files belong to the default profile. A missing or corrupt generation
  stops the rotation there and leaves older backups alone. If a protected
  file blocks a save, preserve the slot and its backups together and choose
  another slot. The files are replaced separately, so an interruption can
  leave two identical generations.
- **Continue.** Game Over checks manual slots 1–3 and the autosave in
  the active profile. It ranks each slot by the modification time of
  its first readable generation, newest first. Ties keep that menu order.
  It tries a slot's primary and backups before the next slot. A removed
  map or incompatible party can make a readable save unusable. If nothing
  loads, Game Over displays the load error and still offers Title.
  Use Load to choose an explicit slot.
- **Format.** v3 disk slots carry a profile and a decimal FNV-1a checksum
  over the canonical JSON without the checksum field. This detects
  accidental corruption. It provides no authentication. The original
  profile also accepts unchecked v1 and v2 slots. Migration renames v1
  actors to party and adds an empty encounter list to v2. Native
  `saveData` and `restoreData` exchange editable in-memory snapshots.
  Use `saveSlot` and `loadSlot` for checked disk storage.
- **Playtests.** New reports record `saveVersion` and hash the complete
  v3 snapshot. Unversioned reports retain the original v2 snapshot layout
  for verification. Both include the scene hash. Unknown versions are
  rejected before input playback.
- **Checkpoints.** Started project spawners on the saved map use their
  Tiled object IDs. They retain the surviving enemy records, positions,
  levels, health, boss phases and respawn waits. Empty fights stay started.
  Loading rebuilds survivors without rolling a new group or posting defeat
  or phase rewards. AI paths, swings, temporary effects on enemies, loose
  drops and enemies outside those spawners are transient. Save at a
  settled simulation boundary after processing rewards. Missing maps,
  incompatible spawners or missing survivor definitions reject that
  generation before scene replacement. The existing party checks reject
  incompatible equipment in stat-driven projects. Legacy projects without
  stats can discard removed inventory items.
- **Scripts and travel.** Set a game-defined label with `setScriptResume`
  or Lua `world.set("campaign.resume", "watch.second")`. On load, read
  `scriptResume()` or `world.get("campaign.resume")` and dispatch a known
  continuation. Save reward flags with the marker and clear it when done.
  No script stack or arbitrary code runs from the marker. Slots refuse a
  queued transfer and the fade before its midpoint. The normal arrival
  autosave runs after placement. A successful restore cancels a pending
  transfer. A failed preflight leaves the pending transfer alone.

### 15.12 Party, cutscenes and game flow

- **Party:** a roster of `PartyMember`s with a controlled leader; others follow and fight with ally brains. Switching the leader swaps control and the camera target. Members can join and leave through Ink or Lua.
- **Player controller:** movement, jump, interact, attack and ability slots mapped to input actions (§7.6), with configurable buffering and coyote time for jumps onto ledges.
- **Cutscenes** are Lua coroutines (§14) on the `cutscene` API: lock input, letterbox, move the camera (in pixel steps or eased), move actors along nav paths, play animations, run dialogue, wait, fade. Cutscenes are skippable: skipping fast-forwards to the end state through `Engine::step`-style catch-up or an authored skip handler.
- **Game flow:** a state machine for boot → title → new game or load → play → pause → game over → continue → credits. **Stock screens** built with the `ui` toolkit: title, options, save/load, pause, inventory, equipment, stats, abilities, journal, shop, dialogue, fast travel, game over, credits, and the HUD (health and resource bars, ability bar, interaction prompt, tracked quest, boss bar, damage numbers). Every stock screen is themeable and replaceable.
- **As built (M13.6):** `rpg::Party` keeps the roster and moves the `PlayerController`, the camera and the members' `Follower`/`Brain` between them on leader changes; ally brains use the calm state `follow`, leashed to the leader. The engine keeps party members across maps (taking a map-spawned one off its map for good).
- **As built (M12.9):** the HUD (`app/rpg_hud.*`, `Engine::setHud`) draws the first player's resource bars and ability bar while no screen is open; the tracked quest and boss bar come with M13–M14. Inventory, equipment, stats and abilities share one tabbed character screen (`app/character_screen.*`). Ability slots are `Abilities::bindings` (action and ability pairs).

**As built (M14.4–M14.7).** A project opts in with `"titleScreen": true`. New game runs the start script and `game.over` or `game.credits` select the end screen. A shop-only NPC opens its shop immediately. A scheduled NPC names map spawn points and activities in hour ranges such as `6-18 market work, 18-6 inn sleep`. The cutscene coroutine drains timed commands when skipped and finishes moves at their authored endpoints. Since M24.4, skip reveals dialogue choices and waits for player input.

#### Inventory navigation (M23.4)

Open **Pause → Character → Items** in a project using the stock game flow.
Focus or hover over an item to read its description or compare the current
equipment modifiers on the left with the candidate on the right. The stock
shop uses the same item library. Equipment records need the referenced stats
in `data/stats`. Down from Buy or Sell focuses Trade. The arrows change
the item and the minus and plus buttons change the quantity.

| Action | Mouse | Keyboard | Controller |
|---|---|---|---|
| Use or equip directly | Click | Return | South |
| Move a stack | Hold and drag | E, then directions | West, then D-pad |
| Finish a move | Release over a target | Return | South |
| Cancel a move | Release outside the panel | Escape | East |
| Use a shortcut in play | Click its button in Items | 1 or 2 | Left or right stick click |
| Close Items or the shop | Back | Escape | East |

Drop on another **occupied** stack to swap their positions, on **Equip**
to wear gear, or on a shortcut to assign a usable carried item. The bag
stays packed. An empty cell represents available capacity. Hover over the
footer arrows while dragging to reach another page. With a shortcut
focused, Interact clears its assignment. Change Interact and both shortcuts
in **Options → Controls**. The hints use the active input device and the
current bindings.

A move stores the source index and stack snapshot. It changes nothing until
the destination and source pass validation. Equipment swaps stage the bag
before updating the worn item, stats and sprite layers. Shortcuts reference
item IDs, so exchanging stacks preserves assignments and using or selling
the last copy clears them. The optional two-string `quick` field travels
with the inventory in character saves. Older inventories start unassigned.
Stock gameplay checks the controlled player's shortcuts once per press
outside menus, transitions, cutscenes and training. Games with custom flow
can call `useQuickItem` or handle item effects directly with `rpg::useItem`.

### 15.13 Localisation and accessibility

- **String tables (D22):** CSV files with a key column and one column per locale, cooked to per-locale JSON. Records, UI and Ink lines refer to keys; `obskur_cook strings` extracts Ink line ids and reports missing or unused keys.
- **Locale switching** at runtime reloads text. Fonts declare glyph coverage; a locale can name its own font set.
- **As built (M11.4):** tables live in `strings/` of every mount (the engine ships `strings/engine.csv` for its stock screens; a project's table adds keys or replaces the engine's). `strings/locales.json` names each locale and may give it a UI font; the last mount's file wins, so a project repeats the engine's locales it keeps. Widget text and `say` lines written `@key` are keys (`@@` for a literal `@`); `tr(key)` serves C++ and Lua. The locale lives in the settings (`text.locale`). `obskur_cook strings <tables> --scan <folders> [--strict] [--out <dir>]` checks and cooks; at runtime a CSV beats a stale cooked file beside it. A font's glyphs are its coverage: switching to a locale whose text its font cannot draw logs the missing characters.
#### Accessibility preferences (M23.5)

Open **Options → Video → Interface size**. UI scale enlarges bitmap text
and controls together. Integer scaling respects the available screen space.
High contrast uses dark opaque panels, white text and a bright focus border.
Number ability slots replaces the stock initials and the live HUD's ability
icons with stable slot numbers. Charge counts and cooldowns keep their
gameplay values. Games can still draw their own interface.

NPC subtitles move ambient lines from floating speech bubbles into a
stationary stack above the prompt and ability bar. Each line uses the
speaker's name when available, wraps at word boundaries and splits long
compounds. The most recent lines get space first. Captions beyond the
available height are clipped to whole lines. Menus and scripted dialogue
take priority. These subtitles cover authored NPC barks, without automatic
audio transcription. **Video → Combat feedback** also offers reduced motion
(camera shake), flash intensity, impact sounds and vibration.

The `accessibility` group in `settings.json` holds the optional booleans
`highContrast`, `numberedSlots` and `subtitles`, all off by default. Scale,
combat feedback and locale keep their existing groups. Character loads
leave these preferences alone. See the [review frames and reproduction
steps](../art/courtyard/README.md#accessibility-review).

---

## 16. Game projects and shipping

### 16.1 Project layout

```
my_game/
├─ game.json              title, version, resolution, start map and spawn, start party, theme, locales, save version
├─ maps/                  Tiled .tmj/.tsj + the generated Tiled project
├─ sprites/               Aseprite sources + committed PNG/JSON exports
├─ data/                  records by type (items/, enemies/, abilities/, quests/, …)
├─ dialogue/              .ink sources + committed .ink.json
├─ scripts/               Lua
├─ strings/               CSV string tables
├─ ui/                    themes, 9-slices, fonts
├─ audio/  palettes/  environments/  prefabs/
└─ native/ (optional)     C++ game module: components, systems, record types
```

The VFS (§13.3) mounts the project folder, then the engine's built-in assets (stock UI theme, fonts, devart), so a project overrides any engine asset by path.

### 16.2 `obskur_player` and game modules

See [Project runtime ownership](PROJECT_RUNTIME.md) for the optional `systems` flags, startup validation and lifetimes.

- **`obskur_player <project>`** runs a project. Development builds include the editor (F1) and hot reload; shipping builds read the packed archive and contain no editor.
- **Game modules:** a project with `native/` gets a generated CMake target that links the module into its own player build. The module registers components, systems, records and Lua bindings through one entry function. Projects without native code use the prebuilt player.
- **`game.json` (M11.1):** `title`, `version`, `resolution`, `startMap` (required), `startSpawn`, `player` (a prefab spawned at the spawn when the map has no `PlayerControl` entity), `prefabs` (the map's prefab folder, `prefabs` by default), `environment` and `startScript` (a Lua chunk run as a coroutine once the map is up). Later milestones add the party, theme, locales and save version.
- **Native module build (M11.1):** `obskur_add_game_player(<target> PROJECT <folder> SOURCES <native/*.cpp>)` generates a `main` that calls `obskur::playerMain` with the module's entry function `void obskur_game_module(obskur::GameModule&)`. The entry registers components (before the start map loads, so its prefabs can use them) and fills the module's `start` and `sceneReady` hooks.

### 16.3 Cooking and validation

`obskur_cook` grows sub-commands for projects: `new` (from the template), `aseprite`, `tiled-project`, `ink`, `strings`, `validate` (records, references, maps, warps, Ink knots and functions, string keys, assets), `archive`, and `package`. A generated GitHub Actions workflow in the template runs `validate` and the project's replay tests on every push.

As built (M11.6): `validate` checks game.json and what it names, maps and their Entities classes, prefabs and the files they name, Lua syntax, record structure (ids, bases; fields and references for the types a game's own validator registers) and string keys, each problem with file and line. `new` copies `templates/project/`, whose `.github/workflows/ci.yml` builds the engine's player and cook tool, validates the project and runs it headless.

### 16.4 Packaging

`obskur_cook package <project> --platform <os>` builds the packed archive and bundles it with the matching player build, icon and metadata: a Windows zip or installer, a macOS `.app` (signing and notarisation hooks), a Linux AppImage. Store integrations (Steam achievements, cloud saves) are extension E13.

### 16.5 Template and sample game

- **Project template:** `obskur_cook new` creates a minimal playable project (one map, a player, a door, an NPC with dialogue, a chest, a quest, a slime) with the stock UI theme.
  As of M11.6 the template is one map with a spawn and a lit beacon, a player prefab, Lua scripts, a string table and sample records; the door, NPC, chest, quest and slime arrive with the milestones that build them (M12–M14).
- **Sample game:** a small but complete RPG built only from data, Ink and Lua, kept in the repository as the end-to-end test of the engine and the reference for the guides.

---

## 17. Editor and debugging: Dear ImGui

Development builds (`OBSKUR_EDITOR=ON`) include a docking editor, toggled with F1. Shipping builds compile it out completely. In game projects the development `obskur_player` is the editor (D16): it opens a project, plays it, and edits its data live.

**Engine panels:**

| Panel | Function |
|---|---|
| Viewport | The game rendered to a texture at integer scale. Clicking picks entities through CPU picking. Overlays: grid, chunk bounds, nearness and height under the cursor. |
| Entities | Filterable list (name, tags, components); spawn from prefab; delete |
| Inspector | Edits any component through `entt::meta`; changes apply live; save back to the prefab or environment JSON |
| Environment | Time of day, sun, ambient, fog, wind, weather, LUTs, palette mode, light bands, all with live preview |
| Lights | List with gizmos and radii; solo and mute |
| Render | Buffer viewer (§9.12), pass toggles, per-pass GPU timings, draw-call and instance counts |
| Physics | Box2D debug draw annotated with z-spans: walls as quads from their bottom to their top (ledges and the boundary in their own colours), bodies and triggers as footprints at both ends of their span, triggers lit while a body is inside; body inspector |
| Assets | Loaded assets, reference counts, reload buttons, missing-asset report |
| Console | Log with filters; Lua REPL when scripting is on |
| Profiler | Frame-time graph and phase timings; Tracy connection when enabled |

**RPG panels:**

F1 → RPG opens these tools as sections in one ImGui window. The [designer walkthrough](DESIGNER_WALKTHROUGH.md) covers the command syntax, Tiled project generation, playtest reports and replay. Map reachability follows the warp graph. Quest reachability scans literal start calls in Lua and Ink source. Dynamic starts may need manual review.

| Panel | Function |
|---|---|
| Database | Table and form editor for every record type, generated from `OBSKUR_RECORD` metadata: search, create, duplicate, inherit, reference pickers, inline validation errors; saves back to the JSON files and hot-reloads. Built on `data::RecordDb` (M11.5), which edits the files rather than the loaded records, so bases and unset fields survive a save |
| World state | Live flags and variables with search, edit and watch; per-map deltas of the current map |
| Quests | All quests with stage, objectives and progress; jump to a stage; reset |
| Dialogue | Ink story inspector: current knot, variables, choice history; start any knot on any NPC; locale preview |
| Combat | Hit and hurt box overlay, damage log with the formula breakdown, AI brain state and perception cones, navigation grid and paths |
| Balance | Damage and stat calculator against any enemy record, loot table simulator (N rolls), experience curve plot |
| Cheats | God mode, give item, set level, warp to map and spawn, teleport by clicking the viewport, set time of day, kill all |
| Saves | List, load and inspect slots; diff two saves; run migrations |

The editor opens with a default dock layout (Viewport and Environment on the right, Console along the bottom, the game frame in the see-through centre). The Viewport's clicks go through `Engine::pickEntity`: extraction keeps each sprite quad's entity beside the render list, and the pick tests those quads at the pixel against the atlas's alpha bitmasks and nearness planes exactly as the depth test resolves them, with terrain in front hiding a sprite. Every engine panel above is a dockable window, switched from the small stats window in the corner of the game view; the Profiler's phase and system times come from the scheduler, which times each system of the last fixed step (wall clock, never read by the simulation). The Entities and Inspector panels sit on `sim/scene/inspect`: an entity's registered components become prefab field values with an edit widget each (bool, number, vector, colour, enum, asset path, text), an edit goes through `setField` and the component's emplace function (so construction hooks see it, and it applies at once), and Save prefab writes the entity in the prefab format, with asset paths relative to the new file. A `Name` component labels entities in the list; Tiled object names fill it. The Console reads the log's history (`log::history`, the last 2000 messages).

Cheats and RPG panels are also reachable as console commands, so automated tests and playtesters can use them.

**Through M15, map structure stays in Tiled.** The ImGui editor tunes, inspects, edits data and saves presets. It does not duplicate a map editor (a full in-engine level editor is extension E3). Tiled integration goes beyond import: the generated Tiled project carries RPG classes and data-id enums (§13.1), and a Tiled extension script shows warp targets and validation results.

### 17.1 Map document contract

Tiled remains the interchange format and external editor under D9. The
[headless document](../engine/src/editor/map_document.hpp) stores ordered
JSON separately from the runtime import described in §13.1. Runtime data
omits editor metadata and must never be used to regenerate a source map.
Only editor targets and tests consume the document library.

- **Editable input.** Use a finite isometric `.tmj` in Tiled JSON format
  `1.10` (including Tiled 1.12 exports), positive dimensions and 32×16
  tiles. Supply a tileset list with ascending positive first GIDs and
  external `.tsj` sources. Only flat tile layers with plain uint32 GID
  arrays and object layers with numeric x and y are supported. Keep flip
  bits, object shapes, array order, custom classes and unknown fields.
  Encoded layers, chunks, groups, image layers, templates, text objects
  and tile objects are read-only.
- **Identity.** The virtual map path and positive object ID identify an
  object across layer moves. Layer IDs have a separate namespace. The
  next counters must exceed every allocated ID of their kind. Reject
  duplicates, including object IDs reused across layers. Never renumber
  during import or use array indices as persistent identities.
- **Paths.** Resolve external tilesets and nonempty file properties on
  maps, layers and objects relative to the map’s virtual parent. Reject
  absolute paths and escapes above the project. Preserve original spellings
  in JSON. Class payloads are opaque. The document does not open referenced
  files or validate gameplay records. Use the existing cook checks as well.
- **Fidelity.** Preserve JSON values and key order through serialization.
  Whitespace, escaping and decimal spellings may change. Integers use
  signed or unsigned 64-bit storage and decimals use double precision.
  Reject duplicate JSON keys, ambiguous property names, embedded raw NULs
  and floating magnitudes at or above 2⁵³ to catch integer overflow.
  Unsupported input exposes a diagnostic and cannot serialize.
- **External changes.** Compare a fresh binary read of the same map with
  the bytes captured at open. Missing or unreadable files and even a
  whitespace-only difference count as conflicts. A caller must check
  again before replacing a file. The document serializes in memory.
  The session below handles publication and recovery.

The [document tests](../tests/unit/editor/map_document_test.cpp) include
both gardens, both Hollow Bell maps, Tiled features and unsupported inputs.

### 17.2 Transactions and recovery

[MapSession](../engine/src/editor/map_session.hpp) owns one authoring
document. Select object IDs explicitly, then apply one command to the
selection. Creation and duplication allocate fresh IDs. Translation and
rotation use Tiled coordinates and degrees about each object origin.
Grouping writes a reserved integer property `obskurGroup` on members
without reordering layers. Duplicate copies start ungrouped. References
between copied objects follow the copies. Deleting a target still referenced
by a surviving typed object property fails. Nested class values and plugin
fields stay opaque.

Each accepted command stores a snapshot of the ordered tree and selection.
Undo and redo restore both. A new edit discards redo history. The title
marks unsaved changes with an asterisk and unsupported input with
`[read-only]`. Dirty state compares against the last successful save even
after undo. History costs one document per command, so this implementation
targets small maps.

```cpp
using namespace obskur::editor;
// originalBytes came from a binary read of project / "maps/town.tmj".
MapSession session(MapDocument::open("maps/town.tmj", originalBytes));
if (session.select({2, 3}) && session.transform(8, 0)) {
    const auto result = session.save(project);
    // Inspect result before closing or switching maps.
}
```

**When a save stops partway through**

1. Keep the adjacent `town.tmj.obskur-pending/` folder. Its `original`
   holds the bytes read at open. Its `edited` holds the proposed file.
   The `ready` marker appears only after both streams close. A second
   save refuses to overwrite a pending folder.
2. Open the map from disk in a fresh session. If its bytes match the
   pending original, call `recover(project)` to restore the validated edit
   into undo history. Inspect the result, then call `publish(project)`.
   An incomplete or malformed edit must be inspected manually.
3. On `Conflict`, compare the live map, original and edit before resolving
   in Tiled. The editor checks the source again immediately before atomic
   replacement. If Tiled wins a race at replacement, also inspect
   `publishing/map` (Linux and macOS) or `publishing/map.old` (Windows)
   for the displaced version. The live path may already contain the editor
   version. Back up the entire pending folder before moving it aside and
   reopening the chosen map. An abandoned `publishing/` directory blocks
   another publication until inspected.

Linux and macOS exchange files on the same filesystem. Windows uses
`ReplaceFileW` with a backup. Unsupported operations report an I/O error.
This protects against interrupted application writes. It does not guarantee
power-loss durability or lock out third-party writes through open handles.
Only save to a trusted project root. The editor rejects existing symlinks
below it. Use the same project root throughout a session.

### 17.3 World workspace

Open a loose project such as `games/courtyard` in a development build.
Press F1 and enable **World**. Work on a copy if you want to keep the
example unchanged. Save writes to the loose map that supplied the scene.

1. Choose a floor and a **Drop here** target in the hierarchy. Only an
   existing object layer of class `Entities` accepts prefabs. The browser
   lists parsed prefabs from the game's configured folder. Spawn and Warp
   are reserved map types.
2. Drag Chapel, DoorGlow and Warden onto the canvas. Grid rounds world X
   and Y to the nearest 16 units. Turn it off for free placement. On raised
   ground, set **Drop plane Z** to the surface height before dropping.
   This sets the inverse projection plane. The new point inherits terrain
   height at runtime. Rings show authored anchors immediately.
3. Click a rendered sprite to select the visible map object. The renderer
   resolves transparency, occlusion and art density. A runtime actor
   without a map ID can obscure a selection. Use the hierarchy for lights,
   overlapping anchors and new points. Drag a rectangle in either direction
   to select anchors. On stacked maps the canvas keeps the live scene
   visible. Only the chosen floor supplies pins and sprite hits. Set the
   drop plane separately when placing a new object on that floor.
4. Select DoorGlow, set `Light.intensity` and press Enter. Save, change
   the source prefab's radius and intensity, then refresh prefabs. The
   instance keeps its intensity and inherits radius. Reset removes the
   local property. The panel exposes numeric and boolean fields declared
   in the base. Other properties stay in the document.
5. Save before quitting. Closing the panel keeps its working copy in memory.
   **Reopen** asks before discarding it and reading the current runtime map.
   Reload the game to see saved sprites and component changes. The running
   scene behind the pins is a reference and can move independently.

[WorldWorkspace](../engine/src/editor/world_workspace.hpp) uses MapSession
commands. The prefab link is the Tiled type and local fields are dotted
properties read by the normal map loader. No editor-only prefab copy or
runtime dependency on ImGui is required.

### 17.4 Geometry and navigation

In **F1 → World → Geometry**, the plan shows the current working copy
from above. Coordinates are zero-based cells. Pick a brush, enter the
width and height in cells and click the upper-left cell of a stamp.
Each stamp is one undoable edit. The first matching layer on this floor
receives the stamp. A missing layer is created with it. **Erase** clears
the chosen tile layer over the rectangle.

The palette reads the map's external tilesets. Use `level`, `hole` and
`shape` tiles with Height, top art with Ground and face art with the
matching cliff direction. Cliff paint changes the visible face tile.
Height differences create the actual drop. A slope needs a matching
terrain style to render. The sample town's `slopes.tsj` uses regions of
the engine's existing devart terrain sheet, copied into the project.

**Reproduce the raised room** on a disposable copy of the sample town.
The 10 × 10 town starts level. Existing gameplay objects stay in the map.

1. Stamp Height tile 3 over 6 × 4 cells at (2, 1). Switch to 1 × 1
   and put tile 24 at (4, 5) for north-facing stairs.
2. Stamp a Spawn named `entry` at (4, 8). Put a Warp at (4, 2) with map
   `town.tmj` and spawn `entry`. Destination paths are relative to this
   map. A same-map target can refer to an unsaved spawn.
3. Block the south edge at (4, 2) from Z 16 to 48. Enable **Preview route**
   from (4, 8) to (4, 2). The path climbs the stairs and enters the warp
   cell from the side. Undo the edge and compare. Collision boxes and
   edge blockers use the same absolute height spans as runtime walls.
4. Add a rectangular zone with an exposure adjustment, or place a point
   light with radius and intensity. To move or edit a compatible object,
   select its ID in the World hierarchy, return to Geometry, enter the
   desired brush settings and enable **Replace selected** before stamping.
   The command retains the ID and unrelated properties.

The plan previews cell levels, slopes, top overrides, cliff edges,
collision outlines, zone and warp bounds, light radii and route cells.
Red cells are blocked for the default navigation agent. The preview
builds from the serialized document using the game loader, static walls
and A* with radius 4, height 24 and step-up 4. Dynamic actors and
game-specific links are outside this preview. Tiles and navigation rebuild
after edits, which targets small maps. Refresh tiles after external art
changes. Keep spawn names stable when other maps refer to them.

#### Detail brushes

In **F1 → World → Geometry**, use the [meadow fixture](../tests/fixtures/meadow)
as a palette example. In a disposable copy, set `startMap` to `details.tmj`
in `game.json`. The plain and decorated maps are separate test inputs with
no warp between them. The validator reports the unused map as unreachable.

1. Select **Foliage** and load **Wildflowers** from Saved. To make another
   brush, enter a different biome name and the path to a weighted tile set
   such as `flowers.tsj`, relative to the map. Choose a rectangle and stamp
   a density tile from `details.tsj`. Its first tile gives full density
   and its second gives a quarter. A tile with no density property gives
   full density. Green dots indicate the resulting densities in the plan.
2. A nonempty stamp saves the brush on a named `GroundCover` layer. Its
   `biomeBrush` name is unique per floor. Changing the set, density or
   cluster size on the next stamp updates the entire named layer. Erasing
   all its cells retains the preset. Settings live in this map.
3. **Surface decal** paints a flat visual tile on a `Decor` layer marked
   `detailDecal`, one unit above the surface. Use the third tile of
   `details.tsj` for fallen leaves. Decals skip holes and non-full cells,
   never import tile collision and appear as rings alongside other decor.
4. **Exclude details** with any nonempty tile draws an orange slash and
   suppresses named foliage and marked decals on that floor. Stamp Erase
   on the same `DetailExclude` layer to restore the original placements.
   Ordinary Decor and legacy ground cover keep their existing behaviour.
   The mask affects placement cells. Tall sprites can overlap nearby cells.

The runtime samples an integer lattice using `coverSeed`, cell and floor.
`clusterSize` from 1 to 32 is the lattice spacing in cells. Zero gives
uniform density. Bilinear interpolation produces a multiplier from 0 to 2
for each cell. Brush density must be positive and at most 32. The product
with the painted tile density and cluster factor is capped at 64 items per
cell per brush. Each cell scatters independently with the existing visual
random stream. The [combat replay](../tests/render/combat_test.cpp) compares
health and simulation hashes on both maps at every step.

#### Modular structures

The **Structure** brush in **World → Geometry** stamps a run of segment
prefabs as one undoable selection. For an example, copy the
[chapel kit](../tests/fixtures/chapel) into a scratch project, retaining
the relative paths of `prefabs` and `sprites`. Use `blank.tmj` as its
start map and enter `chapel.json` as the kit path relative to the map.
The checked-in examples use a 16-unit cell and one art texel per unit.

| Example | First cell | Rising diagonal | Layout |
| --- | --- | --- | --- |
| [Bell gate](../tests/render/goldens/chapel_bell.png) | 8, 12 | Off | `wall+window+roof wall+ivy+roof arch wall+roof corner wall+ivy` |
| [Vine court](../tests/render/goldens/chapel_vine.png) | 12, 16 | On | `wall+ivy wall+window+roof wall+window+roof arch wall+ivy+roof wall+window corner+roof wall` |

**Preview both joins** shows both projected outlines. White dots are
joins and green spans are openings. Hover over the plan to check the
chosen footprint. Click to place the run. The editor reads the solid
segments into its route preview. Use Play to check the final art.
The ground must be full and level throughout, including the last endpoint.

Each space-separated module uses the kit's `span` in cells (1–32) and
`x` or `y` prefab name. Runs advance along +X or −Y. A corner switches
axis after its own span. Join windows, ivy or roof strips to a matching
span with `+`. A layout supports up to 128 pieces including attachments.
The kit expects plain PNG segment prefabs with just Sprite and SegmentProp.
The segment's endpoint determines its depth plane. Walls and corners use
that same span for collision. The arch is open across its whole span,
with no overhead collision. Attachments use a positive depth bias below
one and add no collision. Each image spans exactly the projected width,
with a pivot at its left foot. Both orientations are checked before placement.

The layer records the kit, layout and orientation. The objects retain
prefab links, an editor group and typed Tiled object references for the
structure root, attachment host and roof group. Move them together by
selecting the group. Editing the kit layout affects future stamps. Individual
pieces can be detached manually, and the metadata does not constrain their
motion. The roof pieces here are eaves. The cutaway also works with larger roof sprites.

#### Occlusion reveal

For a tree, enable `Sprite.reveal` and place its pivot at the trunk base.
The canopy can reveal only when its base is closer along the ground
than the interpolated feet of the active `RevealFocus`. Equality stays
opaque. A south wall uses Y, an east wall X, and a segment uses its
vertical plane. For two wall sprites sharing the nearest (+X, +Y)
corner of a building, set the Tiled boolean `revealCorner` on both
objects. Both coordinates of the focus must be behind that corner
before either wall can reveal. This keeps the opposite wall solid when
the actor stands beside the building. See the [Millrace example](../art/courtyard/README.md#ride-around-the-chapel).

The renderer still applies the depth, radius and dither tests to
eligible pixels. Flat sprites and terrain tiles retain their original
per-pixel rules. Room cutaways below are a separate whole-sprite effect.

#### Interiors and overlapping floors

To reproduce [the chapel interior](../tests/fixtures/chapel/interior.tmj),
start with Bell gate. In **F1 → World → Geometry**, choose **Cutaway** on
floor 0 and enter the first wall's object ID (1) as **Structure root**.
Stamp **Nave** at cell (8, 8), size 7 × 4, with **Hide roof** checked.
Then stamp **Aisle** at (10, 9), size 4 × 2, with just **Hide walls and
trim** checked. Each stamp is independently undoable.

The brush writes unrotated rectangles of class `Cutaway` on a `Cutaways`
object layer. The typed `structureRoot` reference must point to an
Entities object identifying itself as the root. A room's `hideRoof`
(default true) affects roof modules linked by `roofGroup`. Its
`hideWalls` (default false) affects matching walls, corners, arches,
windows and ivy linked by `structureRoot`. Missing roots and invalid
rectangles are skipped with a warning.

Follow the player with `Scene::follow`. As their feet pass north through
the arch at x = 184, the eaves disappear below y = 192, then the walls
below y = 176. Turn back at y = 152. Each group returns at its own edge.
Rooms include their minimum edges and exclude their maximum edges.
Any matching room can hide a part. Losing the follow target removes
the cutaway. Extraction omits hidden sprites and their pick entries.
Collision, light components and authored visibility are unchanged.

For a click-to-move game pass the same floor index to
`Engine::pickEntity(pixel, floor)` and `Engine::pickDestination(pixel,
floor, grid)`. Use target pixels and the current map's navigation grid
for that actor. The first resolves opaque texels and terrain depth
within that floor. Omitting the floor retains the ordinary frontmost
hit. The second requires a walkable top or slope and returns a
`NavCell`, leaving pathfinding to the caller. The Geometry plan likewise
uses its selected floor for both endpoints. The inspector's general
viewport still targets the frontmost visible object.

On stacked maps the player controller, sprite picker and cutaways use
the highest surface at or below each foot. This includes airborne actors
over a surface and excludes positions over a void. Keep the origin at
the feet, especially for elevated props. Bridge undersides sit half a
level below the upper surfaces. The vertical solver checks the nearest
deck above step height at the body's centre before accepting an upward
move. This complements the static navigation clearance test and the
height-aware side contacts. It does not provide swept volume collision
for arbitrary overhanging sprites.

### 17.5 Play and stop

With the development `obskur_player` beside the editor, open **F1 → World**
in a loose data project. Choose a named spawn and **Play spawn**. For a
different start, right-click the World canvas and choose **Play cursor**.
The cursor follows the same grid, floor and drop plane as placement.
It requires an Entities layer and a point inside the map. Choose walkable
ground. The temporary spawn never enters the source document.

The player opens a second window. On projects with a title screen, choose
**New game** in that window. The normal project startup installs gameplay
systems and runs the start script. The source simulation pauses while the
second process runs. Close the preview window or click **Stop** in the
original World panel to resume. Stop terminates the child and discards its
map, save slots, settings and bindings.

**Keep one lighting change**

1. Place a Light in Geometry mode, or use a prefab with a numeric
   `Light.intensity`. Start a preview with the edit still unsaved.
2. In the second window, open **F1 → World** and select that lamp in the
   hierarchy. Adjust **Intensity** to see the live result. Click **Propose
   lamp**. Only the last proposal for the starting map can return.
3. Stop and review the object ID and value in the original window.
   **Discard lamp** drops the proposal. **Apply lamp** writes one property
   into the working copy. Undo, redo and Save work as for other edits.
   Application requires the same source document snapshot and lamp ID.

[Preview](../engine/src/editor/preview.hpp) copies regular files into a
new temporary directory and replaces the staged map with the serialized
working copy. It sets the copied manifest's start map and spawn and gives
the child a separate `--pref-path`. The stock player uses its built-in
engine assets. Native modules, symlinks and nested previews are unsupported.
Use trusted projects. This isolates game state and files for normal play
and provides no operating system sandbox. Allow disk space for a full
project copy. A crash can leave an `obskur-preview-*` temporary directory.

### 17.6 HUD layout editor

In a development build, start a loose project such as `games/belfry` and open
**F1 → HUD layout**. The editor uses `hud.json` beside the active project's
`game.json`. A project without a layout starts with an empty canvas. No file
is created until you save. Use the [live bindings](#177-live-hud-bindings)
to connect an instance to gameplay.

**Try the layout**

1. Choose **Example** to add the portrait, resource bars, quest panel,
   target bar and four ability slots in one undoable edit. Drag the portrait, release it and choose
   **Undo**. A whole drag is one command.
2. Select `slot1` in the hierarchy. The four slots share the **Ability**
   component. Change its size or nine-slice to see all four update.
   **Make unique** copies a component for an individual instance.
3. Switch **State** between Normal, Focused and Disabled. Check all three
   **View** sizes. These preview settings stay outside the document.
4. Switch **Theme** from Project to Frost and choose **Undo**. **Save**
   and **Reopen** should show the same arrangement and project colours.
   The Amber and Frost variants tint the project's existing frame art.

**Build your own**

**Add** creates an instance. **Duplicate** shares the selected component.
Give each instance and component a unique name within its own list using
letters, digits, dot, underscore or hyphen. Choose an earlier instance as
**Parent** or leave the instance on the canvas. A parent lays out children
in list order inside its padding. Free honours both anchor axes. Row and
Column use the anchor across the flow and the gap along it. Offset applies
last. A component's preferred size is constrained by Min, Max and the
available parent size. Moving past an edge or overfilling a row can clip
content. Select it in the hierarchy and adjust its offset, size or parent.
Reparent or delete children before removing their container.

Choose a named nine-slice and text colour from the project theme, or
`none` for an unframed container. Focused and disabled states look for
the slice name with `.focused` and `.disabled` appended. A missing variant
uses the base frame. A missing frame uses a plain rectangle. The editor
uses the game's UI draw commands and borrows its texture handles for
the preview. View sizes smaller than the canvas may downsample the preview.

**Storage and recovery**

Version 1 accepts 32 components, 128 instances and 256 KiB per document.
The [layout reader](../engine/src/ui/hud_layout.cpp) rejects duplicate
keys, unknown fields, invalid references, cycles and unsupported versions.
Invalid source files stay read-only. **Retry** after correcting the source.
The session retains up to 64 undo steps and marks unsaved changes with
an asterisk. Closing the panel keeps the session while the engine runs.

Saving uses the [same staged publication as maps](#172-transactions-and-recovery).
A first save requires hard-link support to publish the complete file
without replacing a concurrent creation. Existing documents use atomic
exchange. To resume an interrupted staged save, open the unchanged
project, choose **Recover**, inspect the recovered layout and choose
**Publish**. If the source changed, keep the external file and the
`hud.json.obskur-pending` directory. Compare `original` and `edited`
with the current file before resolving the conflict manually. A failed
write or interrupted publication can require manual recovery.

### 17.7 Live HUD bindings

Choose **F1 → HUD layout → Example**, then choose **Data** to preview
Captions, Empty, Full, Long text or Missing icon. These views use sample
values and leave the running game untouched. Use **Binding** to change an
instance independently of its shared frame. Save and return to gameplay
with the menus closed. The project reads `hud.json` on startup, and
development builds poll for changes when hot reload is enabled.
Native integrations can call `Engine::reloadHud()` to refresh on demand.

**Auto** recognises the names below. Other IDs default to a static caption.
An explicit binding adds an optional `binding` string to the instance.
Choose `caption` to keep static text on an instance with a reserved ID.

| Binding | Source and fallback |
| --- | --- |
| `portrait` | Current party leader or controlled player. Looks up `portraits/<PartyMember.key>.png`, then falls back to the display name or a question mark. |
| `hp`, `mp` | Current resource divided by its maximum, using the colours in `HudDesc::bars`. Missing stats hide their widgets. |
| `target` | Name and health from `HudDesc::boss`. Projects with actors supply the engaged boss. A game can provide a different target through that callback. |
| `quest` | Tracked active quest and first open objective, including progress. Long text ends in an ellipsis where space allows. |
| `slot1` through `slot8` | Ordered pairs in the leader's `Abilities.bindings`. A slot shows the definition's icon, active state, charges and remaining cooldown. An omitted icon uses the ability name. A missing image shows a question mark. |
| `caption` | The instance's authored text. |

The cooldown shade covers the fraction remaining clockwise from noon.
Games may supply `HudDesc::portrait(actor)` to return a virtual image path
and `HudDesc::charges(actor, abilityId)` to return a count or `std::nullopt`
to hide the count. The default shows one when ready and zero during
cooldown. These are display values. Spending and replenishing charges
remain gameplay decisions. Keep callbacks free of side effects.

The engine resolves bindings each frame, even when there is no simulation
step. Missing targets and finished quests hide their descendants too.
Image refresh reuses one texture per binding. Loading an invalid layout
or removing the file restores the stock HUD when enabled. New layouts
in a project that had no HUD at startup may require a restart to enable
the HUD. An intentionally empty layout draws no widgets.

### 17.8 Record relationships

In a development build, open **F1 → Database**, select a record in
**Table** or **Form**, then open **Relationships**. Follow a row in
**Used by** to the defining record. For example, an item can lead to
a loot table, then another table and finally the enemy that drops it.
The pickers under **References defined here** replace one existing
reference. Follow the base to edit an inherited field at its source.
Use **Form** to add a field.

1. Enter a replacement in **new id** and click **Preview rename**.
   Expand a file for the removed and added lines and the two complete
   documents. The comparison uses the editor’s two-space JSON formatting.
   The file keeps its original path and record order.
2. Review the project scripts. The list includes Lua, Ink and compiled
   Ink even when they contain no literal match. Hidden paths, symlinks,
   build directories and other mounts are outside the scan. Also check
   prefabs, maps, formulas, bindings and existing saves manually.
3. **Apply to open documents** rechecks the proposal and validates the
   graph before replacing the in-memory documents. **Undo rename** restores
   the most recent rename until Save. Earlier unsaved changes survive.
   Editing an affected document or introducing a dependency on the new
   ID can prevent undo. **Reopen from disk** discards all pending edits
   after confirmation.

`data::RecordDb` discovers base and typed `Ref<T>` fields. Projects can
supply `RecordDb::Grammar` to identify ordered byte ranges in strings.
The engine supplies `rpg::recordGrammar()` for quest rewards and selected
objectives, loot, stock and currency, NPC shops, enemy and encounter
links, weighted abilities and ranges, combos, cancels, projectiles,
equipment abilities, faction relationships, stat costs and status references. A missing target produces
a diagnostic on its owner. The editor reserves objective and reward
keywords when replacement would change meaning. Set implicit defaults
such as shop currency explicitly before renaming their targets. Quest and stage IDs
are coupled by qualified keys, so rename these together in source.
Custom expressions and dynamically constructed IDs require project review.

**Validation and repair**

The Database lists the last validation results above the toolbar.
**Open form** matches the ID at the start of the message to a record from
the same source file. It clears the filter and pending rename preview,
preserves draft edits and opens the owner of the broken reference. Records
of another type with the same ID in a different file stay unmarked.
File-level errors or ambiguous targets keep their diagnostic text without
a shortcut. Fix malformed JSON in the original file, then reopen the
database. The [designer exercise](DESIGNER_WALKTHROUGH.md#the-reed-road)
walks through repairing a shop entry and testing both quest outcomes.

**Save and recovery**

Save requires a writable project on a filesystem with hard links.
It checks the original record snapshots, rejects validation errors and
stages the whole batch under `.obskur-records-pending` in the project.
The editor links the originals into `before/`, verifies the replacements
in `after/`, publishes them, then reloads the registry. A failed
publication rolls back in reverse order. Keep other writers closed while
saving. Readers can observe intermediate states and a crash can interrupt
publication.

If the recovery directory remains, stop the editor, copy the project and
recovery directory to a safe place and compare both trees to the live
files. Restore the originals or finish applying the staged set consistently.
A newly created file has no original. Move the recovery directory aside
only after reviewing the result. Reopen and validate the database before
resuming edits. A new batch never replaces a pending recovery directory.

### 17.9 Actor trials

**F1 → Database → Actor trial** compares an enemy with a target faction,
class, level and one optional piece of equipment. [Try a new caster in
Ashbell](../games/belfry/README.md#try-a-new-caster-in-the-editor).
Select **Edit form** to change a definition. Brain, Ability, Loot and Damage
open the corresponding forms. After a successful trial the brain and
ability buttons follow the chosen attack. Changes invalidate the trial.

- **Drafts.** `RecordDb::snapshot()` loads a detached registry from validated
  documents, including unsaved edits. The preview builds the RPG libraries
  with stats, statuses, combat and actors enabled. A project needs those
  definitions to run a trial.
- **First decision.** A separate flat scene spawns the enemy, applies the
  chosen health percentage and lets the boss system switch phases. It
  presents a stationary target at the chosen distance and waits up to four
  60 Hz ticks for an attack warning. The panel shows the actual state changes,
  attack geometry and authored phase durations. If no attack starts, check
  allegiance, sight, resource costs and attack ranges.
- **Animation.** Select an animated entity under Entities to preview the
  ability clip on its sheet. Scrubbing uses a copy of the animator. If the
  ability has no clip the timeline follows the selected animator. Prefab
  hooks, animation events, scripts and custom AI are outside this trial.
- **Damage.** The target levels with the class progression and receives the
  chosen item’s modifiers. `DamageRules::forecast` evaluates the same formula
  as gameplay, rounds the ordinary and critical amounts separately and
  weights their mean by the critical chance. Damage saturates at the largest
  representable signed integer. For casts with projectiles the comparison
  uses the projectile’s own power and element. It measures one contact,
  excluding misses, subsequent status ticks and additional hits.
- **Drops.** The forecast filters weighted entries by enemy level, expands
  nested tables and adds guaranteed items. For a single-pick probability
  `p` and `n` independent picks the chance of at least one drop is
  `1 - (1 - p)^n`. Mean quantities include stack sizes and repeated drops.
  Each row describes an item independently, so percentages can sum to
  more than 100%.

The seed supplies separate random streams for the AI decision, damage and
loot. Samples (1–10,000) repeat damage and loot for the chosen cast and
enemy. Compare predicted and observed columns with the same seed after an
edit. The preview bounds nested loot expansion, weighted draws and totals
before sampling. Reduce sample count or simplify the table if the requested
work exceeds the preview budget. To test collision, animation markers,
movement or scripting, play the encounter itself.

### 17.10 Quest and dialogue flow

Open **F1 → Database → Quest flow** in `games/sample`. Select `crypt`,
then **Trace stages and check knots**. Each row shows the predecessor,
any/all objectives with their conditions, the next stage or terminal
outcome, and grants. An empty next field follows the record order.
**Inspect** and **Edit stage** open the corresponding form. Fix record
validation errors before tracing. Repeat the trace after external edits.

The trace follows the first stage and authored successors. Scripted entry
points and prerequisites in Lua or Ink need a separate check. An unreachable
stage can be intentional. The tool flags identical grants (kind, target
and amount) within a list, along the start route and on completion.
Repeated payments may be deliberate. The knot check opens each NPC's
exported story and attempts the configured jump in a disposable runner.

1. Choose `mira`, leave the knot blank for her default and use `{}` as the
   sample world. **Start / restart** reads the latest exported file.
2. Ask for directions, then accept the quest. Expand **Choice history** and
   **Preview state** to see how the private quest counter changed.
3. Restart with `{"quest.crypt.stage":2}`. Mira should say “You found it!”
   Set `item.<id>` to a positive count to seed the bag. Other fields take
   scalar values. Use dotted world names for Ink globals with double
   underscores. The locale resolves `@key` strings. Literal text stays as
   written. Edit the source in Inky, export the `.ink.json` again and restart.

Each run uses a validated draft snapshot, fresh player, inventory, quest
tracker, strings and world. Item, flag and quest calls use that state.
XP, shop, sound and cutscene requests appear in the effect log. Custom
externals require the game. A run stops at 512 lines or 64 choices. Cyclic
quest links or quests over 128 stages block the preview. Use trusted project
exports. These bounds cannot interrupt an individual Ink runtime call.

### 17.11 Cutscene and sound timeline

Start a new game in `games/sample` and stay in town. In **F1 → Timeline**,
open `welcome` with **Open / new**. Choose **Play in game**, close F1 and
listen for the bell. Cancel or hold confirm to skip. Mira still waits for
a reply. Accepting her quest changes the live game. Play again to see how
her conversation reflects the quest stage. The arrival counter stays at one.

To author another sequence, enter a new ID of up to 64 lowercase ASCII
letters, digits, underscores or hyphens. **Open / new** loads or creates a
draft for `timeline-<id>.json` in the project root. Choose a track, set the
start tick and **Add cue**. Click its bar or select its numbered row to edit
it. Use **Undo** and **Redo** for draft changes. **Save** checks and
publishes the file. **Recover** restores a pending edit against a matching
original. Check the contents before saving. If the disk copy changed, keep
both versions and reconcile them before removing any pending directory.

From a Lua coroutine, call `cutscene.timeline("welcome")` outside
`cutscene.play`. The call waits for completion and returns false if the
sequence cannot start or a command fails. From C++, use
`engine.cutscene().playTimeline("welcome")` and check `timelineActive()`
and `timelineError()`. Start in gameplay with menus closed. Only one
director sequence can run at a time.

Version 1 has a `cues` array with up to 128 entries. Each uses `track`,
`at` and `duration` in fixed simulation ticks, ending by tick 36,000.
The compiler orders endpoints before starts, then preserves array order.
Tracks can run together. Timed clips on the same track cannot overlap.

| Track | Fields and behaviour |
| --- | --- |
| `camera` | Pan to projected view centre `x`, `y`. Restore the original camera and follow target on exit. |
| `move` | Pathfind a named `actor` to world `x`, `y` at `speed`. At clip end or skip, finish at the destination as in `cutscene.move`. Allow enough time to walk. |
| `animation` | Play clip `value` on an actor with an Animator. Restore its prior animation when the cue ends. Game systems can still change its animation. |
| `speech` | Display `value` as a line, optionally naming an `actor`. |
| `fade` | Set `value` to `out` for black or `in` to reveal the scene. |
| `music`, `ambience`, `sound` | Use a project or engine sound path as `value`. Music and ambience loop alongside existing background audio. Sound plays once. The director stops its voices at clip end, skip or exit. |
| `talk` | Use zero duration, a named NPC and an optional knot in `value`. End visual clips first. Timed playback pauses until Ink finishes. Skip reveals choices and waits for a player selection. |
| `reward` | Use zero duration, a unique `grant` ID, an integer world counter in `value` and a positive `amount`. Place it after a conversation in the array to wait for the outcome. |

Rewards use a world flag `timeline.<id>.grant.<grant>`. Keep these IDs
stable across edits and reserve `timeline.*` for markers. Replaying a
sequence in the same world cannot duplicate the grant. Loading an earlier
save restores the flags from that save. A failure stops subsequent cues and
keeps earlier grants. Ink and Lua effects follow their own rules. Use the
quest tracker or explicit world checks for conditional or one-time effects.
Playback checks actor names and reads audio files up front. Clip resolution
and sound decoding still belong to the animator and audio backend.

---

## 18. Build, testing and verification

### 18.1 Build

- **Tools:** CMake ≥ 3.28, Ninja, and one of: MSVC 2022 (17.10+), Clang 17+ / AppleClang 15+, GCC 13+.
- **Presets** in `CMakePresets.json`: `windows-msvc`, `macos-clang`, `linux-gcc`, `linux-clang`, each in `debug` / `release` / `dev` (release with editor) variants, plus `asan` (ASan + UBSan) on Linux and macOS.
- **Compiler flags:** warnings as errors in CI (`/W4`, `-Wall -Wextra -Wpedantic`). No fast-math and no floating-point contraction (`-ffp-contract=off`; MSVC `/fp:precise`) in `obskur_core` and `obskur_sim`, so deterministic trigonometry and the simulation give the same bits on every platform. `clang-format` and `clang-tidy` configs live in the repository.
- **Dependencies:** `cmake/Dependencies.cmake` holds every pinned `FetchContent_Declare` from §5.1. glad output is generated once and committed under `third_party/glad/`.
- **CI** (GitHub Actions):
  - Windows, macOS and Linux each build and run the unit tests.
  - Linux additionally runs the golden render tests under Xvfb with Mesa llvmpipe, plus the ASan job.

### 18.2 Tests

| Layer | Tool | What it covers |
|---|---|---|
| Unit | doctest (`obskur_tests`, headless, links `obskur_sim`, `obskur_ui`, `obskur_rpg`) | Nearness and projection maths, terrain → geometry, cliff rules, Tiled and Aseprite import, prefab and meta serialisation, physics height rules (step-up, ledge policies, bridges, jumping onto ledges, 3D triggers), event ordering, OKLab and LUT generation, Lua bindings |
| RPG rules | doctest, headless | Record loading and validation, stat formulas and modifiers, status stacking, inventory and loot, damage pipeline, height-aware hit tests, navigation and pathfinding, brains, quest tracking, Ink binding and external functions, world-state deltas, save round trips and migrations, UI focus navigation |
| Content | `obskur_cook validate` | The sample game and the project template have no dangling references, missing assets or missing string keys |
| Playthrough | replays of the sample game | A recorded playthrough of the sample game reaches its end state with identical world-state hashes on every OS |
| Render golden | `obskur_render_tests`: hidden SDL window, GL 3.3 core | Deterministic scenes driven by `Engine::step(n)`. The low-resolution framebuffer is read *before* upscale and compared to committed PNG goldens, exactly or with a per-channel tolerance of 1 or less. |
| Invariants | render tests | Texel integrity (random sprite placements reproduce source texels exactly) · neutral-light identity · palette closure · determinism (two runs give identical frames) |
| Replays | input recordings + `Engine::step` | Regression scenes: same inputs, same frame hashes |

### 18.3 Verified in this environment (2026-12-14)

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

## 19. Performance budgets (mid-range laptop iGPU, 60 Hz)

| Item | Budget |
|---|---|
| Whole frame | < 8 ms (half of the 16.6 ms frame) |
| Fixed-step simulation incl. Box2D | ≤ 2 ms with 2,000 dynamic bodies |
| RPG systems (AI, combat, quests, status effects) | ≤ 1 ms with 100 active enemies and 8 party members |
| Pathfinding | ≤ 0.5 ms per step (request budget), 128×128-cell map |
| Map transition | ≤ 500 ms from warp to first frame on the reference machine, behind a transition |
| Extraction and upload | ≤ 1 ms for 20,000 instances |
| GPU, all passes at 640×360 (the default 240×135 costs less) | ≤ 4 ms |
| Draw calls | < 40 |
| Heap allocations per frame in the engine | 0 in steady state (frame arenas) |

---

## 20. Public API sketch (C++)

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
        .resolution = {.width = 240, .height = 135, .scaleMode = ScaleMode::IntegerExpand},
        .world      = {.tileSize = 16, .levelHeight = 16},
        .render     = {.camera = CameraMode::Pixel, .shadows = ShadowQuality::Heightfield,
                       .lightBands = 5, .palette = "palettes/dusk.hex"},
        .firstScene = makeScene<Forest>(),
    };
}
```

The sketch above is the engine API for C++ games. A **game project** (§16) uses the same engine through data, Ink and Lua, and C++ only when it wants to:

```json
// data/items/weapons.json
[{ "id": "item.iron_sword", "name": "str.item.iron_sword", "icon": "ui/icons#sword",
   "category": "weapon", "slot": "main_hand", "value": 40,
   "modifiers": [{ "stat": "atk", "flat": 6 }], "layer": "sprites/gear/iron_sword.json" }]
```

```ink
// dialogue/town.ink
=== mira ===
#speaker:mira #portrait:worried
{ quest_stage("q.lost_ring") == 0: The ring my mother gave me is gone. Can you find it? }
* [I'll look for it.] ~ start_quest("q.lost_ring")
* [Not now.]
- -> END
```

```cpp
// native/module.cpp (optional C++ game module)
struct Burning { float dps; };
OBSKUR_COMPONENT(Burning, dps)

void burnSystem(SystemContext& ctx) {
    for (auto [e, burn, stats] : ctx.registry.view<Burning, Stats>().each())
        stats.damage(e, burn.dps * ctx.dt, Element::Fire);
}

void obskurGameModule(GameModule& m) {
    m.systems().add(Phase::Combat, burnSystem);
    m.records().add<WeatherShrine>();   // a game-specific record type
}
```

---

## 21. Repository layout

```
obskurengine/
├─ CMakeLists.txt · CMakePresets.json · .clang-format · .clang-tidy · .gitattributes
├─ cmake/                 Dependencies.cmake · Warnings.cmake · Sanitizers.cmake
├─ docs/                  ARCHITECTURE.md · ROADMAP.md · guides (Tiled, Aseprite, scripting, Ink, data, first RPG)
├─ engine/
│  ├─ include/obskur/     public headers (obskur.hpp + per-module)
│  └─ src/
│     ├─ core/  platform/  gfx/  render/  audio/  script/  editor/  app/  ui/
│     ├─ sim/   assets/  world/  physics/  scene/  anim/  particles/  fx/  input/  data/
│     └─ rpg/   state/  stats/  items/  combat/  ai/  actors/  dialogue/  quests/  flow/
├─ shaders/               common/ (projection, nearness, normals, bayer, oklab, lights) · passes/
├─ third_party/glad/      generated GL 3.3 core loader (everything else via FetchContent)
├─ apps/                  player/ · sandbox/ · demos/ (one per milestone)
├─ tools/                 cook/ (aseprite, tiled-project, ink, strings, validate, archive, package, new, lut, palette)
│                         · devart/ · tiled/ (project, extensions)
├─ assets/                engine built-ins: stock UI theme, fonts, devart output, palettes
├─ templates/project/     the project created by `obskur_cook new`
├─ games/sample/          the sample RPG (§16.5), a game project like any other
└─ tests/                 unit/ · rpg/ · render/ (scenes + goldens/) · replays/
```

---

## 22. Roadmap

Each milestone ends with a runnable demo, CI passing on all three operating systems, and an updated document. The ImGui overlay exists from M0, and every milestone adds its debug panels. M0–M8 build the style engine. M9–M15 build the game layer, RPG framework and tools. The [production roadmap](ROADMAP.md#production-roadmap) proposes M16–M28. These rows describe future work. Existing decisions remain in effect until their implementation PRs record any changes in §25.

| M | Milestone | Scope | Acceptance |
|---|---|---|---|
| **0** | Foundations | CMake, presets, pinned dependencies, CI matrix. SDL3 app via main callbacks, GL 3.3 context via glad, fixed-step loop, logging, doctest, golden-test harness (hidden window, readback, PNG compare), ImGui overlay with frame stats. | Builds on Windows, macOS and Linux; one unit test and one golden test pass in CI |
| **1** | Pixel-perfect 2D | `gfx` RAII layer, texture arrays plus `stb_rect_pack`, instanced quads, low-res target plus integer upscale (all scale modes), camera (pixel and smooth), first `devart` | Texel-integrity test; 10k sprites in ≤ 3 draw calls |
| **2** | Isometric projection and depth | Nearness planes, depth buffer, upright and flat surfaces, height grid → chunk tops and cliff faces, bias rules | §4.5 worked-example scenes pass as goldens |
| **3** | Simulation | EnTT scene, phases, dispatcher, meta registration; input actions (keyboard and gamepad); Box2D integration with height-aware contacts and the vertical solver; 3D triggers; extraction with interpolation | Controllable character on multi-level terrain; physics height-rule suite green |
| **4** | Content | Aseprite import and animation (directional, events, slices); Tiled import per §13.1; Tiled project export; cliff rules; segment props; hot reload of textures, shaders, maps | A Tiled-authored map renders and reloads live, with an animated hero |
| **5** | Lighting | G-buffer, normal and emissive maps plus defaults, hemisphere and sun, point and spot light quads, banding and dither, light sprites and emitter slices, translucent forward pass, render debug panel | Neutral-light identity holds; lighting goldens |
| **6** | Shadows and grounding | Contact/blob decals, silhouette shadows, heightfield with dithered ray-marched sun and light shadows | Shadow goldens; GPU budget met on real hardware |
| **7** | Colour and atmosphere | OKLab palette LUT plus dither, grading LUTs and vignette, time-of-day cycle, height fog, cloud shadows, light shafts, pixel bloom, `dusk` preset, environment panel | Palette-closure test; day/night demo |
| **8** | Living world | Particles (emissive, ambient emitters), ground cover with actor bending, weather, wind sway, water and reflections, palette cycling, occlusion reveal, zones | A forest-and-river showcase scene with the §1.2 dusk courtyard |
| **9** | Game layer | miniaudio (buses, spatial, ambience zones, reverb); pixel UI, fonts and rich text; the `ui` widget toolkit with focus navigation; scene stack, transitions and tweens; options and title flow | Title screen → options (rebinding, audio) → a walkable scene with music, fully gamepad-navigable |
| **10** | Editor and scripting | Engine ImGui panels (§17); Lua 5.4 + sol2 bindings, coroutines, hot reload, REPL | The M9 demo's door and a cutscene run in Lua and hot-reload; every engine panel exists |
| **11** | Game projects and data | `obskur_player` and project layout; record registry and validation; world state and persistent ids; string tables; database editor; project template | A template project runs in `obskur_player`; records hot-reload and validate in CI; the locale switches live |
| **12** | Characters, items and combat | Stats, modifiers, levels, status effects; interaction; items, inventory, loot, equipment layers; hit and hurt boxes; damage pipeline and feel; abilities and projectiles; HUD and character screens | An arena demo where the player fights, loots and equips gear; RPG rule suites green; a recorded fight replays to identical hashes |
| **13** | Enemies and the world | Navigation grid, pathfinding, steering; perception and brains; enemies, spawners, bosses; map transitions, persistent map state, world clock; party and followers | A two-map dungeon with enemies that chase across levels, a boss and a companion; cleared state persists across map changes |
| **14** | Story and saves | Ink dialogue and dialogue screen; quests and journal; cutscenes; NPCs, barks, schedules, shops; save system; game over and continue | The vertical-slice RPG (town, NPC dialogue with choices, a quest, a shop, a dungeon and boss, save and continue) plays start to finish |
| **15** | RPG tooling | Tiled RPG classes and data enums; world-state, quest, dialogue, combat and balance panels; cheats; content validation in CI; playtest capture | A designer adds a quest with an NPC, dialogue, reward and warp without C++ or a restart; CI rejects a broken reference |
| **16** | Integrated RPG runtime | Stock player, combat, AI, lifecycle and persistence | An encounter authored in records and scripts runs in the stock player, survives travel and reload, and completes a quest through combat events. |
| **17** | Art direction and scalable rendering | Art scale, rendering profiles, atlas capacity and screen-space costs | One courtyard can switch between two authored art sets while collisions, interactions and recorded gameplay remain equivalent. |
| **18** | Materials and lighting | Surface authoring, shadow softness, light spill and atmosphere | The tree and torch illuminate different surfaces convincingly at dusk while the classic preset retains its palette and sharp silhouettes. |
| **19** | Integrated world editing | Tiled-compatible documents, edit history and isolated play mode | A designer builds a playable room in the editor, reopens it in Tiled and returns without losing authored properties or persistent IDs. |
| **20** | Terrain, foliage and architecture | Terrain rules, deterministic dressing, buildings and visibility | A designer paints a courtyard, walks under an arch and enters a roofed room with correct visibility, collision and navigation. |
| **21** | Animation and modular characters | Animation graphs, equipment, attachments and rider composition | An equipped hero runs, turns, attacks and rides in eight directions with consistent feet, attachment order and hit timing. |
| **22** | Combat feel and effects | Timing, enemy telegraphs, visual effects, audio and feedback | A player can learn and defeat a two-phase enemy from visible and audible cues with optional feedback disabled. |
| **23** | HUD and interface production | UI layout, themes, accessibility and input parity | The full game loop works with keyboard, mouse or controller at both art scales and in both sample languages. |
| **24** | Visual RPG authoring | Record forms, quest graphs, Ink previews, timelines and validation | A designer authors a branching encounter and its rewards, previews both outcomes and fixes a broken reference without C++ or a restart. |
| **25** | Large worlds and persistent state | Region loading, asset lifetime, background simulation and recovery | Repeated travel through a connected region preserves world changes and returns memory to a documented steady range. |
| **26** | Optional RPG modules | Progression, reputation, crafting, companions and mounts | Two projects use different module combinations. Disabling a module leaves the core sample playable and validation explains every missing dependency. |
| **27** | The Silent Chapel reference game | Original art, authored encounters and an end-to-end production trial | An independent creator changes an encounter using the public tools, then plays the finished game from title to credits in both visual styles. |
| **28** | Hardening, profiling, packaging and documentation | Release validation, archives, native packages, sample and guides | Meet §19 on reference hardware, verify the approved higher-resolution budgets and ship tested desktop packages and reproducible guides from a clean checkout. |

---

## 23. Risks

| Risk | Mitigation |
|---|---|
| macOS has deprecated OpenGL (it stops at 4.1, and Apple could remove it) | GL confined to `gfx`/`render` (§5.2); portable subset (§9.1); SDL_GPU backend as extension E4 |
| Procedural placeholder art cannot show the final aesthetic, and the look depends on authored content | The Aseprite path arrives in M4. Authoring guides. Sheet linter in `obskur_cook`. |
| Box2D is 2D, so the height layer could misbehave in edge cases (fast falls past ledges, stacked floors) | All contact decisions go through one documented rule (§8.2) and a dedicated test suite. The mover API is available as a kinematic fallback. |
| The billboard approximation fails for wide or volumetric props | Block props, depth-offset maps, `depthBias`, and reveal (§4.6) |
| The heightfield stores one z-span per texel, so overhangs and bridges cast approximate shadows | Per-light opt-in; tags to exclude occluders; contact AO as the baseline |
| EnTT 4.0 is a new major version (July 2026) | Pinned tag; EnTT usage concentrated in `sim/`; fallback to the 3.16 line is a contained change |
| sol2 compile times and its Lua 5.4 ceiling | Bindings isolated in `obskur_script`; scripting is optional for the engine core; Lua 5.4.9 pinned |
| inkcpp is a community runtime (pre-1.0) and may lag behind Ink language features | Pinned tag and pinned `inklecate`; dialogue confined to `rpg/dialogue` behind an engine-owned interface; a binding test suite runs the sample game's stories; the compiled JSON format is stable and documented, so a replacement runtime is a contained change |
| RPG scope is large and can starve the style engine of polish | The RPG framework sits on a finished style engine (M0–M8); each RPG milestone ends in a playable demo; systems beyond the vertical slice are extensions |
| Data-driven design becomes a hidden programming language | Formulas are a small fixed expression language; anything more goes to Lua or C++. Validation and the database editor show errors at authoring time. |
| Save compatibility breaks as content changes | Game-state saves keyed by stable ids (D19), versioned migrations, save round-trip tests, and old saves from the sample game kept as test fixtures |
| Navigation on a cell grid looks robotic | String-pulling, steering and per-agent clearance; authored links for jumps and drops |
| Golden images differ between llvmpipe and real GPUs | Goldens come from CI llvmpipe; comparison of the pre-upscale framebuffer with a tolerance of 1 or less; GPU-specific paths kept minimal |
| Smooth camera vs pixel grid wobble | `pixel` mode as the default; the trade-off is documented (§4.7) |
| Scope creep: an engine is unbounded | Milestones are vertical slices; review each proposed extension against a playable use case before scheduling it (§24) |

## 24. Extensions

The original roadmap kept these extensions separate. The proposed continuation evaluates E3 in M19, E8 in M25 and parts of E12 and E18 in M26. These proposals leave D9 and the existing Tiled workflow in force until the corresponding design review.

- **E1:** indexed/ramp shading mode. Sprites are stored as ramp indices, and light selects a shade along artist-defined hue-shifted ramps.
- **E2:** oblique 3/4 projection (the v0.3 baseline, `screen = (x, y − z)`) as an alternative projection module, for games in the classic straight top-down style.
- **E3:** a full in-engine level editor in ImGui.
- **E4:** SDL_GPU rendering backend (Metal, Vulkan, D3D12).
- **E5:** GPU particles via transform feedback.
- **E6:** screen-space sun shafts through foliage.
- **E7:** pre-baked pixel-art rotation cache.
- **E8:** chunk streaming for very large worlds.
- **E9:** reading `.aseprite` files directly.
- **E10:** web build via Emscripten + WebGL2, which the portable GL subset keeps open.
- **E11:** turn-based battle module (a battle scene with turn order and party commands) on the same stats, abilities and items.
- **E12:** crafting and gathering.
- **E13:** store integrations: Steam achievements, cloud saves, rich presence.
- **E14:** mod support: extra project folders mounted over the game.
- **E15:** procedural dungeons from authored room chunks.
- **E16:** local co-op for a second party member.
- **E17:** spreadsheet import and export for records.
- **E18:** mounts: riding, mounted movement and combat. Rendering a rider on a mount is already covered by paper-doll layers and `attach:*` slices.

## 25. Decision log

| Date | Decision | Change |
|---|---|---|
| 2026-12-13 | v0.1 | Initial baseline: TypeScript + WebGL2, custom ECS, LDtk |
| 2026-12-14 | v0.2: D1–D3, D7–D14 | Switched to C++20, SDL3, OpenGL 3.3 core, GLM, EnTT 4, Box2D 3.2 with a height layer, Tiled, Aseprite, Dear ImGui, miniaudio, Lua 5.4 + sol2, CMake + FetchContent, doctest + golden tests on Mesa llvmpipe. Projection, depth, lighting and colour design (D4–D6, §3–4, §9) unchanged. |
| 2026-12-14 | v0.3: D15–D22; D7, D10, D12 refined | Scope widened to a complete engine for building entire action RPGs. Added the RPG framework (§15), game projects run by `obskur_player` (§16), JSON game data records, Ink dialogue through inkcpp, game-state saves (snapshots kept for tests and quicksave only), a retained `ui` widget toolkit (§12 no longer leaves widgets to games), grid navigation, string-table localisation, RPG editor panels (§17), and roadmap milestones M9–M16 (old M9–M11 regrouped). Lua is the game-logic language of projects; `OBSKUR_SCRIPTING` stays optional for the engine core. Sections 15–23 renumbered to 17–25. Real-time action combat chosen over turn-based (now E11). |
| 2026-12-14 | v0.3, M1.1: `obskur_shader_preprocessor` (§6.3) | The `gfx` shader preprocessor builds as its own GL-free target inside the render module, so the headless `obskur_tests` can test it without linking GL (§6.2 rule 2). No other change. |
| 2026-12-14 | v0.3, M2.1: nearness planes in projected world coordinates (§4.3) | Planes `(a, b, c)` are expressed over `(x, y − z)` rather than camera-relative `sx, sy`, so per-chunk static instance buffers (§10.4) need no update when the camera moves. The maths live in `core/projection.hpp` with a matching GLSL include. No other change. |
| 2026-12-14 | v0.3, M2.2: per-fragment depth (§4.3) | Sprite quads compute depth from their nearness plane in the fragment shader and write `gl_FragDepth`, instead of interpolating it from the corners, so equal planes tie exactly and keep submission order (§4.7). Alpha discard already disables early depth tests, so this costs nothing extra. No other change. |
| 2026-12-14 | v0.4: D4 changed; §1.2 added | The owner's reference picture (§1.2) is 2:1 isometric at 240×135. The projection becomes 2:1 pixel-art isometric, `screen = (x − y, (x + y)/2 − z)`, with nearness `n = x + y + z` (§4.1–§4.5, new worked example); terrain shows south and east faces (§10.2); Tiled maps are isometric (§13.1); default normals, tangent bases and light bounds follow (§9.4, §9.6, §9.7). Oblique 3/4 becomes extension E2. Also added from the reference check: segment uprights (§4.6), light sprites and emitter slices (§9.7), pixel bloom and vignette (§9.11), emissive particles, ambient emitters and ground cover with actor bending (§11), mounts as E18. Nearness planes, depth, snapping rule and the ε foot tie are unchanged in form. |
| 2026-12-14 | Default resolution 240×135 | The owner chose the reference picture's 240×135 as the default low-resolution target (was 640×360), so demos, art, lights and UI are tuned at the scale games use: 8× at 1080p, 16× at 2160p, integer-expand fills other windows. Games still set their own size; `--resolution WxH` overrides it. |
| 2026-12-14 | v0.4, M3.5: terrain walls as segments (§8.1) | Terrain collision walls are two-sided Box2D segment shapes, one static body per chunk, instead of chain shapes. Chain segments collide from one side only, and a terrain wall must stop bodies on both its low side (a cliff) and its high side (the `block` ledge policy, §8.2). No other change. |
| 2026-12-14 | v0.4, M3.8: camera anchored at the view's centre (§4.7) | `Camera::position` is the world point at the view's centre rather than its top-left corner, so a growing view (integer-expand) keeps the followed hero in the middle (audit finding 4). The physics debug draw enumerates shapes with an AABB query instead of `b2World_Draw`, whose callbacks carry no shape ids to look the z-spans up with. Box2D contact recycling is off, because it skips the pre-solve height rule for contacts that only moved in z. |
| 2026-12-18 | M19.1, D9 and §17 | Keep Tiled as the external editor. Use a separate ordered JSON document for a bounded editable subset. Block serialization on unsupported structures and preserve metadata that runtime import omits. |
