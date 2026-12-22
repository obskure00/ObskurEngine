# How a project becomes a running game

[Guide](../ENGINE_GUIDE.md) · [First game](first-game.md) · [Next — gameplay](gameplay.md)

## Choose the smallest extension point

| If you need to change… | Start here | When to go deeper |
|---|---|---|
| Where a particular lamp stands | A Tiled point or an editor placement | Change the shared prefab to affect every instance |
| How quickly all lamps pulse | The script referenced by that prefab | Move expensive per-entity work into a native system if measured |
| What a potion costs | An item record, then validate shop references | Change trading rules in the game module |
| What an NPC remembers | An Ink branch and a stable world flag | Add a saved field only if existing state cannot represent it |
| How a character evades | Ability data, clips, direction and movement policy | Add new collision or targeting logic in a game system |
| An entirely new type of simulation | A registered C++ component and phased system | Extend the engine when several games need the same capability |

The stock [player](../../apps/player/main.cpp) handles ordinary project
folders. A native game links an additional module into its own executable.
Both use the same application and project setup. A third option is a custom
application like [the sandbox](../../apps/sandbox/main.cpp). It owns its
`AppDesc` and may omit the project loader entirely.

## Code map

The [build graph](../../engine/CMakeLists.txt) is an effective reading order.
Start at the bottom for a new primitive. Start with the caller and follow
one event down for a gameplay change.

| Layer | Types to find | Responsibility |
|---|---|---|
| [core](../../engine/src/core) | `Clock`, `Loop`, `Rng`, `JobSystem`, `SpscQueue` | Time, math, jobs, ownership helpers, logging and diagnostics |
| [sim](../../engine/src/sim) | `Scene`, `SystemContext`, `Transform`, `AssetManager`, `Records` | Runtime data, spatial simulation, input, files, content decoding and animation |
| [rpg](../../engine/src/rpg) | `ProjectRuntime`, `WorldState`, `QuestTracker` | Persistent game rules, actors, stats, battles, narrative and saves |
| [ui](../../engine/src/ui) | `DrawList`, `Theme`, screen and layout types | Device-independent menus, text and HUD model |
| [script](../../engine/src/script) | `LuaRuntime`, `ScriptHost` | Optional gameplay language, callbacks and services |
| [platform](../../engine/src/platform) | `Window`, SDL input conversion | Device events, display scale and GL context |
| [gfx](../../engine/src/gfx) and [render](../../engine/src/render) | GL resources, `QuadInstance`, camera and pipeline | GPU mechanisms, extraction, lighting, UI drawing and final display |
| [audio](../../engine/src/audio) | `AudioEngine`, `AudioSystem`, `Soundscape` | Voices, spatialization, zones and buses |
| [editor](../../engine/src/editor) | Map documents, edit sessions and ImGui panels | Authoring and diagnostics in development builds |
| [app](../../engine/src/app) | `Engine`, `GameModule`, `GameFlow`, `DialogueDirector` | Connects the services and owns the outer lifetime |

There is a reason the executable sits above several static libraries.
The tests can advance physics, evaluate damage, change a record and
check a layout without opening a window. The shader preprocessor, render
policy and authoring documents have separate headless targets too. Test
actual pixels in the GL suite. Keep direct graphics calls behind `gfx`.

## Launch and shutdown

1. The `obskur` CMake interface provides [SDL callbacks](../../engine/src/app/entry.cpp).
   `SDL_AppInit` separates display, timing and diagnostic options and
   passes remaining arguments to `obskurMain`. An invalid startup
   description returns failure before the game loop.
2. [playerMain](../../engine/src/app/game_project.cpp) reads `game.json`
   directly from the selected directory. The [manifest parser](../../engine/src/sim/data/game_manifest.cpp)
   checks required fields and feature dependencies. The result fills
   [AppDesc](../../engine/include/obskur/app.hpp). Its start callback
   captures the game settings and keeps the title string alive.
3. SDL initializes video and gamepad support. [Engine::create](../../engine/src/app/engine.cpp)
   constructs the window and GL context, scene, rendering and content
   services. The app mounts engine files before the project. This lets a
   game replace an engine asset by supplying the same virtual path.
4. The optional native `start` hook runs. `startProject` builds definitions,
   loads the map, resolves the spawn, finds or creates the player, sets
   up controllers and the camera, and installs enabled systems. A title
   project enters [GameFlow](../../engine/src/app/game_flow.cpp).
   For a titleless project the start script can run immediately.
5. Native `sceneReady` can now see the placed entities. The callbacks
   subsequently handle events and iteration. A game that loads its own
   scene later must also attach that scene's systems and listeners.
6. `SDL_AppQuit` releases the application state. The engine drops game hooks
   before the scene they may access, detaches scripts and event listeners,
   and clears asset callbacks. GL objects must die while the context
   remains valid. A stored lambda capturing a destroyed subsystem can
   defeat this ordering, so document which owner disconnects each callback.

## Follow one frame

An event and a simulation step are different units. [SDL input events](../../engine/src/platform/input_events.cpp)
update device state. The development overlay can consume an event first.
[Engine::tick](../../engine/src/app/engine.cpp) polls development file
changes when due, drains asset updates, updates prepared travel, then hands
elapsed time to [Loop](../../engine/src/core/loop.hpp). Default simulation
is 60 Hz with an elapsed-frame clamp of 250 ms. Fractional time carries
forward. A 120 Hz display can present two frames across a single tick.
A stalled frame may need several ticks. Use the fixed `dt` in game rules.

During `fixedUpdate` the engine latches actions and axes, or reads an
[input recording](../../engine/src/sim/input/recording.cpp). It captures
the ground ray used for pointer aim so a different window need not change
the target. Prepared travel and transition midpoints run at step boundaries.
Menus and cutscenes see input before the world. A modal screen can keep
its own navigation alive while pausing the world. Dialogue and transitions
can advance even then. An unpaused step runs the scene, combat feedback,
world clock and travel. Game flow, the fixed-update hook and development
capture follow.

[Scene::step](../../engine/src/sim/scene/scene.cpp) visits twelve
[phases](../../engine/src/sim/scene/scheduler.hpp) in this order.

```text
Input → Script → Ai → Gameplay → Physics → PostPhysics
      → Combat → Animation → Fx → Camera → Ui → Audio
```

* Within a phase, systems run in registration order. Adding or removing a
  system from a running system waits for the phase boundary. Queued events
  are dispatched and pending destruction is flushed after each phase.
  Do not assume that a handle saved before a phase still resolves later.
* Physics sees the desired motion. Combat then tests resolved positions.
  Animation can commit root displacement for the next physics pass.
  Applying both velocity and the same motion yourself would move twice.
* Rendering uses an interpolation fraction for the displayed result.
  `Engine::step(n)` instead advances exactly n ticks, then presents once.
  It is a useful test control. It cannot stand in for a benchmark that
  needs n displayed frames.

## What lives where

[Scene](../../engine/src/sim/scene/scene.hpp) owns an EnTT registry, event
dispatcher, scheduler, physics world, input and scene-local state. An
`entt::entity` identifies a registry slot and generation. Components hold
data on that entity. A system queries entities possessing a combination of
components and applies a rule. A `SystemContext` gives it the scene, registry,
dispatcher, random source, input, step index, phase and fixed duration.

A [prefab](../../engine/src/sim/scene/prefab.cpp) describes a collection of
components. [Reflection](../../engine/src/sim/scene/reflect.hpp) supplies
the field names and conversions used by prefabs and authoring tools. A map
instance can override a component field. Map loading merges overrides
before construction so hooks see final values. A mutable component such
as health belongs to one actor. A shared record such as the definition
of a potion belongs to the game. A remembered outcome such as receiving
the potion belongs in [world state](../../engine/src/rpg/state/world_state.hpp).

Use an entity for current-frame work, a stable ID for a saved relationship
and a virtual path for a file. Never write a raw registry handle into a
long-lived quest or assume a numeric atlas ID survives a reload.

## File and worker lifetimes

The [VFS](../../engine/src/sim/assets/vfs.cpp) looks through mounted folders
in reverse order. Use project-relative paths such as `scripts/player.lua`.
A prefab asset field such as `Sprite.image` gets its own base and may
resolve `../sprites/player.png` from `prefabs/`. Do not use an absolute
machine path inside the project. Keep user preferences and saves separate.

[AssetManager](../../engine/src/sim/assets/asset_manager.cpp) resolves and
decodes typed assets. Retain the handle for as long as the asset is needed.
A loading handle can expose a placeholder. Check readiness and failure
before relying on its result. The [job system](../../engine/src/core/job_system.hpp)
can decode on workers. A zero worker count runs jobs inline, useful for
isolated tests. Finalization, callbacks and GPU uploads belong to the
owner thread. Releasing a map must also retire its GPU regions. Compare
the [map cleanup](../../engine/src/app/engine_map.cpp) with
[atlas reuse](../../engine/src/render/atlas.cpp).

Development hot reload polls timestamps, by default every half second.
A reloadable asset changing is different from changing a manifest,
component schema or native executable. Restart for startup configuration
and rebuild for C++. Exercise the second and third load as well as the
first. The [review](../POST_M27_REVIEW.md) shows why repeated travel and
failed updates deserve specific tests.

## Extend the engine from C++

Run the existing example first from the repository root after
[configuring the development preset](tools.md#build-and-test).

```powershell
cmake --build --preset windows-mingw-dev --target native_player
$bin = (Resolve-Path .\build\windows-mingw-dev\bin).Path
& "$bin\native_player.exe" --engine-assets assets --steps 300 --hidden --mute
```

Look for `native: module ready`. The [target declaration](../../tests/projects/CMakeLists.txt)
passes a default project and C++ source files to
[obskur_add_game_player](../../cmake/ObskurGame.cmake). That helper
generates [a small entry point](../../apps/player/module_main.cpp.in).
The default function name is `obskur_game_module`. Its `ENTRY` option
selects an alternative. A folder named `native` alone cannot cause a
prebuilt player to load arbitrary C++.

Read [module.cpp](../../tests/projects/native/native/module.cpp) together
with [Beacon.json](../../tests/projects/native/prefabs/Beacon.json).
The module declares `Spin`, reflects `speed` and `angle` with
`OBSKUR_COMPONENT` and calls `registerComponent` before map load.
Its `sceneReady` adds a named Gameplay system. The system iterates
`registry.view<Spin>()`, adds `speed * dt` to the angle and wraps it at
360 degrees. Change the speed in a project copy to see how one component
definition supports several instances. A new C++ field needs registration,
a rebuild and a policy for loading old content.

For a new native executable, add a target using the helper from within
a CMake project that has configured the engine targets and asset paths.
Use the example's include paths. Only [obskur.hpp](../../engine/include/obskur/obskur.hpp)
and [app.hpp](../../engine/include/obskur/app.hpp) are in the public
include directory. Scene and application internals are available to
source builds and can change. Pin the engine revision and test your module
when upgrading. Prefer a game module for custom rules that one game owns.

### Change a native component without rebuilding

Try this in PowerShell after building `native_player`. The copy includes
C++ files for reference. Only the source linked into the executable runs.

```powershell
$spin = Join-Path $PWD ("build\spin-" + [guid]::NewGuid().ToString("N"))
Copy-Item -Recurse tests\projects\native $spin
& "$bin\native_player.exe" $spin --engine-assets assets --pref-path "$spin-prefs" --hidden --mute --steps 300
```

Open `prefabs/Beacon.json` in the copy. Inside `components.Spin` change
`"speed": 45` to `"speed": 90` and rerun the last command. Compare
the printed speed and angle. [The Lua observer](../../tests/projects/native/scripts/beacon.lua)
reads the component on spawn and at step 30. At 60 ticks per second the
half-second angle changes from **22.5** to **45.0** degrees. The [C++
system](../../tests/projects/native/native/module.cpp) reads the reflected
field once per tick and the script observes the result.

This exercise also shows the limits of a general test. The
[scene hash](../../engine/src/sim/scene/state_hash.cpp) covers the tick,
random state, world time, transforms, body motion and camera. Changing
`Spin` alone left that hash unchanged. Assert the angle explicitly when
testing this module. The stock player can warn about an unknown component
and log a Lua error while still exiting with code zero. The generic cook
validator cannot execute your game module. Check the log and the expected
effect in its dedicated player.
