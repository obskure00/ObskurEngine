# Project runtime ownership

The [M13 demo](../apps/demos/demo_m13/main.cpp) builds its own definitions, installs fixed-step callbacks and keeps the objects that listen for gameplay events alive. A stock project starts through [startProject](../engine/src/app/game_project.cpp). Its optional [GameFlow](../engine/src/app/game_flow.cpp) handles the title screen, menus and inventory. Projects without a title screen can use the same stat and status ticks.

## Try it

In a copy of `games/sample`, add this member to the top level of `game.json`, keeping the existing map and other settings.

```json
"systems": {
  "stats": true,
  "statuses": true
}
```

Run `obskur_cook validate <copy>` and then `obskur_player <copy>`. The sample already has stat records. Enabling effects gives each starting player a status collection. It does not apply an effect by itself. To check the dependency diagnostic, set `stats` to false and repeat validation. Expect `systems.statuses requires systems.stats`.

Both flags default to false. Omit the section for an existing game that supplies its own ticks. The title flow still gives legacy projects inventory and a stat block when records permit. No manifest migration is required. Unknown names inside `systems` and non-boolean flag values are errors.

## Startup and lifetime

| Owner | Responsibility | Lifetime boundary |
|---|---|---|
| Engine | Owns the virtual filesystem through its assets, typed records, world state and active scene. Registers RPG record types. | The native module's start hook runs before project record loading. Its sceneReady hook runs only after successful startup. |
| ProjectRuntime | Builds a nonempty stat sheet from `data/stats` and optionally checks `data/statuses` against it. Cook and startup use the [same builder](../engine/src/rpg/project_runtime.cpp). | The builder result is temporary. Player components hold shared references to immutable definitions. Each actor has its own mutable values. |
| Scene | Owns the registry, event dispatcher and scheduler. Both PlayerControl and PlayerController actors are eligible at startup. | Install status ticks, stat depletion checks and player control in that order. Each enabled callback runs once per simulation step. Loading a map does not register it again. |
| Engine services | QuestTracker and DialogueDirector listen to scene events. ScriptHost attaches when scripting is enabled. | Engine::setScene detaches these services before replacing the scene and reattaches them afterward. A fresh scene needs its own gameplay setup. |
| GameFlow | Owns the item library, ItemSystems and initial save snapshot for title-screen projects. | Reloading items replaces the previous item systems. Flow uses the player's existing project stat block when enabled. |
| Engine map and travel code | Tracks map entities, spawns, warps and tile resources. The registry owns the actual actors. | [Map replacement](../engine/src/app/engine_map.cpp) and [party travel](../engine/src/app/engine_travel.cpp) operate within the scene. Do not retain map entity IDs across replacement. |

A native module that registers a gameplay callback named `stats` or `status` must leave the corresponding project switch off. Startup checks these names before loading the map. A custom callback registered under a different name is the module author's responsibility. An enabled stat setup also treats record loading issues as startup failures. With both switches off, the existing loader continues to log issues and use valid records.

[Save restoration](../engine/src/app/save_game.cpp) rebuilds definitions from records. An empty effects array means the actor can still receive statuses. An absent field has the legacy meaning. The [project tests](../tests/render/project_test.cpp) exercise both controller paths, reject double registration and apply a timed effect after reload.

M16.1 covers the first two callbacks in the demo. Ability, combat, hitbox, perception, brain and enemy listeners still belong to the demo. M16.2 and M16.3 move their setup into the project path. M16.4 covers persistence across the integrated encounter.
