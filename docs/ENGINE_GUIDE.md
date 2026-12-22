# ObskurEngine guide

**[Build your first game](guide/first-game.md)** · [Engine internals](guide/runtime.md) · [RPG systems](guide/gameplay.md) · [Art and sound](guide/presentation.md) · [Editor](guide/authoring.md) · [Command reference](guide/tools.md)

ObskurEngine runs a 2D isometric world at a fixed simulation rate.
A game can be a directory containing a manifest, maps, data and scripts.
The stock player knows how to assemble those into a playable scene.
When a game needs new C++ behaviour, it can link a dedicated executable
against the same engine. The examples here follow the engine through
M27 and the [subsequent engineering review](POST_M27_REVIEW.md).

## Where to start

| If you want to… | Start with | What you should get |
|---|---|---|
| Make a game today | [1. Build Willow Fen](guide/first-game.md) | A playable two-lamp puzzle, English and German strings, an ending and a repeatable test |
| Understand the C++ | [2. Follow a frame](guide/runtime.md) | A map of the libraries, entities, resource lifetimes and native extension points |
| Design a role-playing game | [3. Author a playable RPG](guide/gameplay.md) | A route from records and input through combat, quests, optional systems, travel and saves |
| Create the look and feel | [4. Build a readable world](guide/presentation.md) | A way to reason about coordinates, silhouettes, animation, lights, sound and UI |
| Work in the running game | [5. Author and debug content](guide/authoring.md) | A practical editor workflow for maps, forms, quest routes, HUDs and cutscenes |
| Find a command or fix a broken build | [6. Commands and troubleshooting](guide/tools.md) | PowerShell examples for MinGW, asset checks, replay, tests, diagnostics and measurement |

For a quick look, [run The Silent Chapel](../README.md#play-a-game).
To learn by making changes, start with the puzzle. Then follow
[The Reed Road](DESIGNER_WALKTHROUGH.md#the-reed-road) and
[design a Chapel side room](../art/chapel/trial/README.md). Each exercise
uses fresh output. You can compare your edit to its starting project and
discard the experiment without replacing the originals.

## How the pieces fit

Think about one lamp in Willow Fen. The map owns its location and name.
The prefab defines its light and script. Two placed instances share a
definition but have independent component values. The script asks whether
the player is close enough, writes a world flag and changes the light.
The renderer reads that light. The text system resolves the message in
the current locale. The game can decide that both lamps together summon
a ferry without teaching the renderer anything about ferries.

```text
Authoring                  Loading and play                    Result
game.json           -->    project loader, mounts, settings
map + prefab        -->    scene entities and components
records + scripts   -->    rules and event handlers
input               -->    fixed updates and world state  -->  saves, when enabled
                           scene + camera + UI            -->  rendered frame
                           cues + listener                -->  mixed sound
```

There are three lifetimes worth keeping separate.

* **The project** contains reusable definitions. Commit the manifest,
  authored sources and required exports together. Use stable identifiers
  for anything a quest, save or script will need later.
* **The current scene** owns live entities. A map change can invalidate a
  reference to an actor. Look it up in the new scene. An editor change to
  a live component may disappear when the map reloads.
* **The campaign** carries selected facts between scenes. Store a reward
  decision against a stable key and check it before granting the reward.
  To keep it after quitting, enable the corresponding save support and
  test a full restart. A Lua variable alone cannot provide that guarantee.

### A practical change cycle

1. Pick a working example close to your goal. Give your copy its own
   location and preference path. Keep original game data and existing
   saves available for comparison.
2. Identify the owner of the behaviour. For a shorter dodge, start with
   [the move definition](guide/gameplay.md#design-an-attack-or-an-evasion).
   For a character who appears to swap hands, inspect
   [directional layers](guide/presentation.md#sprite-and-material-workflow).
   For an unwanted hit through a wall, check the simulation geometry first.
3. Change one thing. Export any changed sources and
   [validate the project](guide/tools.md#content-pipeline). Inspect errors
   with their file names and record IDs. Resolve the earliest failure first.
4. Play the intended route and its opposite. Try the wrong item, a missed
   hit or an interrupted action. Cross a map boundary and return. Save,
   stop the player completely and load again if persistence is enabled.
5. Turn the expected result into a test. Use a unit test for a rule, a
   [replay](guide/tools.md#playtest-reports) for input and state, and a
   render test for pixels. Ask a player about timing and legibility. A
   correct state hash cannot tell you whether the attack felt fair.

## Project and source index

| Location | Use it for |
|---|---|
| [templates/project](../templates/project) | Minimal game copied by `obskur_cook new` |
| [games/courtyard](../games/courtyard) and [courtyard-dusk](../games/courtyard-dusk) | Compare two presentations of an outdoor scene |
| [games/river](../games/river) | Movement, mounts, water and occlusion |
| [games/belfry](../games/belfry) | Try aiming, dodging, telegraphs and combat feedback |
| [games/sample](../games/sample) | Study the branching Hollow Bell project and replay |
| [games/chapel](../games/chapel) | Follow a campaign through a peaceful route and a boss encounter |
| [art](../art) and [assets](../assets) | Art sources, generators, built-in resources, examples and shaders |
| [apps](../apps) and [tests/projects](../tests/projects) | Executable entry points, focused demos and the native module example |
| [engine/src](../engine/src) | Engine implementation, organized by [layer and responsibility](guide/runtime.md#code-map) |
| [tools](../tools) and [tests](../tests) | Import, validation, example content, measurement drivers and executable specifications |
| [cmake](../cmake), [third_party](../third_party) and [CI](../.github/workflows/ci.yml) | Dependency pins, integrations, configurations and checks |

### Reference shelf

* [Architecture](ARCHITECTURE.md) explains subsystem design and longer-term
  goals. Use the source links for exact signatures and the [roadmap](ROADMAP.md)
  for implementation and acceptance history.
* [Project runtime](PROJECT_RUNTIME.md) gives the record and feature contracts.
  [World scale](WORLD_SCALE.md) covers travel policy. [Atlas limits](ATLAS_LIMITS.md)
  and [quality measurements](QUALITY.md) document resource tradeoffs.
* [Cook and asset commands](guide/tools.md#content-pipeline) cover new projects,
  validation, localization, Tiled, Aseprite, Ink, materials and placeholder art.
  [Art utilities](guide/tools.md#art-utilities) include the source generators.
* [Diagnostics](guide/tools.md#diagnostics-and-measurements) and
  [troubleshooting](guide/tools.md#troubleshooting) cover reproductions,
  render checks, benchmarks and common setup failures.

## What the examples establish

[The tutorial test](../tests/guide_project.py) builds the game from the
printed files and the Python map edit. It checks the duplicate edit, an
idle run, height separation, repeated visits and both completion orders. It moves the player
directly to the lamps. Walk the path yourself to judge navigation and feel.
The second [native example](guide/runtime.md#change-a-native-component-without-rebuilding)
checks the state of a custom component at two speeds. The
[review log](POST_M27_REVIEW.md) separates automated results, software
rendering and observations from people who played the games.

The command examples assume a trusted checkout and tools. The PowerShell
forms target Windows MinGW. Equivalent native commands were exercised on
Linux with a software renderer. The test run does not establish timing on
your hardware or reproduce every manual editor gesture.
