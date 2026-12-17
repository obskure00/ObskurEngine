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

All system flags default to false. Omit the section for an existing game that supplies its own ticks. The title flow still gives legacy projects inventory and a stat block when records permit. No manifest migration is required. Unknown names inside `systems` and non-boolean flag values are errors.

## Startup and lifetime

| Owner | Responsibility | Lifetime boundary |
|---|---|---|
| Engine | Owns the virtual filesystem through its assets, typed records, world state and active scene. Registers RPG record types. | The native module's start hook runs before project record loading. Its sceneReady hook runs only after successful startup. |
| ProjectRuntime | Builds a nonempty stat sheet from `data/stats` and optionally checks `data/statuses` against it. Cook and startup use the [same builder](../engine/src/rpg/project_runtime.cpp). | The builder result is temporary. Player components hold shared references to immutable definitions. Each actor has its own mutable values. |
| Scene | Owns the registry, event dispatcher and scheduler. Both PlayerControl and PlayerController actors are eligible at startup. | Install status ticks, stat depletion checks and player control in that order. The scheduler runs each callback once per simulation step. Loading a map does not register it again. |
| Engine services | QuestTracker and DialogueDirector listen to scene events. ScriptHost attaches when scripting is enabled. | Engine::setScene detaches these services before replacing the scene and reattaches them afterward. A fresh scene needs its own gameplay setup. |
| GameFlow | Owns the item library, ItemSystems and initial save snapshot for title-screen projects. | Reloading items replaces the previous item systems. Flow uses the player's existing project stat block when enabled. |
| Engine map and travel code | Tracks map entities, spawns, warps and tile resources. The registry owns the actual actors. | [Map replacement](../engine/src/app/engine_map.cpp) and [party travel](../engine/src/app/engine_travel.cpp) operate within the scene. Do not retain map entity IDs across replacement. |

A native module that registers a gameplay callback named `stats` or `status` must leave the corresponding project switch off. Startup checks these names before loading the map. A custom callback registered under a different name is the module author's responsibility. An enabled stat setup also treats record loading issues as startup failures. With all switches off, the existing loader continues to log issues and use valid records.

[Save restoration](../engine/src/app/save_game.cpp) rebuilds definitions from records. An empty effects array means the actor can still receive statuses. An absent field has the legacy meaning. The [project tests](../tests/render/project_test.cpp) exercise both controller paths, reject double registration and apply a timed effect after reload.

## Combat and action slots

Enable `"systems": {"stats": true, "combat": true}` in `game.json`. Also set `"statuses": true` for abilities or projectiles that apply effects. Provide faction and ability records in addition to stats. The [integration test](../tests/render/project_test.cpp) builds an example over Minimal with a sword swing on J and a bolt on K. K uses the default dodge input as the second slot in that example.

| JSON file | Example contents |
|---|---|
| `data/stats/base.json` | `{"hp":{"resource":true,"value":30},"mp":{"resource":true,"value":10},"attack":{"value":6}}` |
| `data/factions/base.json` | `{"party":{"neutral":"civilian"},"civilian":{},"foe":{}}` |
| `data/abilities/base.json` | `{"slash":{"clip":"slash","effects":"hitbox","cost":"mp 2"},"cast":{"effects":"projectile","projectile":"bolt","cost":"mp 5"}}` |
| `data/projectiles/base.json` | `{"bolt":{"speed":90,"radius":1,"power":150}}` |

Use these components in a player prefab with a sprite sheet at `slash.json` in the project root.

```json
{
  "components": {
    "PlayerController": {"facing":"East"},
    "Body": {"radius":1},
    "Sprite": {},
    "Animator": {"direction":"E","sheet":"../slash.json"},
    "Faction": {"id":"party"},
    "Attacker": {},
    "Hurtbox": {},
    "Abilities": {"known":"slash cast","bindings":"attack slash, dodge cast"}
  }
}
```

Author the slash as a one-shot clip with a `hit:blade` slice. A three-frame clip can use `1:ability:active 1:hitbox:on 2:hitbox:off 2:ability:recovery`. The two phase events replace the startup and active timers when both are present in order. Recovery uses its timer. Repeating an ability restarts its clip. Without a loaded clip the ability uses its timers, and a sword still needs an animated slice to connect. A projectile's optional `prefab` is a project-relative path such as `prefabs/Bolt.json`.

Each bound action must name a known ability. Cook checks the record references, resource costs and paired slots. Startup checks the actual input actions and player components. Give targets a Body, Hurtbox, Faction and Stats. The default damage rules use hp, attack and defence. Override them with a `rules` record under `data/combat`. The configured health stat must be a resource. The stock HUD displays hp and mp by default.

After player control, the engine installs AbilitySystem, CombatSystem and HitboxSystem. The first two run in Gameplay. Hitboxes run in the Combat phase. A hit reaches the damage system on the next step. A single swing tracks targets it has already hit. The HUD reads cooldowns from the same ability library as the simulation. The engine disconnects these listeners before scene replacement or destruction. Ordinary map travel keeps the scene.

Perception, brain and enemy listeners still belong to the demo. M16.3 covers project setup for those systems and M16.4 covers encounter persistence.
