# Author a playable RPG

[Guide](../ENGINE_GUIDE.md) · [Runtime](runtime.md) · [Next — presentation](presentation.md)

## Read one working game end to end

Run [The Silent Chapel](../../games/chapel/README.md). Its four-map loop
provides a concrete answer to where the engine ends and a game begins.
Read the files in play order, with a second window open to the running game.

| Player action | Authored source | Code to follow |
|---|---|---|
| Start a game as Sedge | [Manifest](../../games/chapel/game.json) and [prefab](../../games/chapel/prefabs/Sedge.json) | [Project loading](../../engine/src/app/game_project.cpp), [title flow](../../engine/src/app/game_flow.cpp) |
| Accept the missing page | [Rill's dialogue](../../games/chapel/register.ink) | [Ink bridge](../../engine/src/rpg/dialogue/ink.cpp), [director](../../engine/src/app/dialogue.cpp) |
| Spend five gold on the ribbon | [Items](../../games/chapel/data/items/records.json) and [shop](../../games/chapel/data/shops/records.json) | [Trading](../../engine/src/rpg/shops/shops.cpp), [shop screen](../../engine/src/app/shop_screen.cpp) |
| Make a promise | [Quest](../../games/chapel/data/quests/records.json) and [objectives](../../games/chapel/data/quest_stages/records.json) | [Quest tracker](../../engine/src/rpg/quests/quests.cpp) |
| Restore the names or challenge the Warden | [Bell](../../games/chapel/scripts/bell.lua), [Warden](../../games/chapel/scripts/warden.lua), [brain states](../../games/chapel/data/brains/records.json) | [Actor systems](../../engine/src/rpg/project_runtime.cpp), [combat](../../engine/src/rpg/combat) |
| Return by the cloister and receive a seal | [Crossing](../../games/chapel/scripts/crossing.lua), [hero](../../games/chapel/scripts/hero.lua) and the final Ink choices | [World state](../../engine/src/rpg/state/world_state.cpp), [travel](../../engine/src/app/engine_travel.cpp) |

The first stage needs `chapel.chosen`. The next needs `chapel.free`.
The last needs `chapel.delivered`. The bell script can release the oath
peacefully. Victory over the Warden can reach the same quest objective.
The script and dialogue preserve which promise the player made so the
epilogue can distinguish them. The quest reward sets `chapel.done` and
grants one seal. The hero script translates completion into the game's
credits flag. This is a useful pattern for a world with several solutions
and a shared return journey.

## Assemble a project

Start from a separate copy. The following commands assume the repository
root and the [Windows build](first-game.md#1-build-from-the-repository-root).

```powershell
$copy = Join-Path $PWD ("build\chapel-lab-" + [guid]::NewGuid().ToString("N"))
Copy-Item -Recurse games\chapel $copy
& "$bin\obskur_cook.exe" validate $copy
& "$bin\obskur_player.exe" $copy --engine-assets assets --pref-path "$copy-prefs"
```

Use a new preferences path after changing incompatible definitions.
Keeping the same path is useful when testing migration or a restart.
Keep the game files and preferences as siblings.

### Manifest and optional systems

The [manifest](../../engine/src/sim/data/game_manifest.hpp) accepts a
title and version, base `resolution`, `worldViewWidth`, `artPixelsPerUnit`,
`terrainSeed`, `startMap`, `startSpawn`, `player`, `prefabs`, `environment`,
`startScript`, `titleScreen`, `training`, `credits` and `systems`.
`startMap` is required. The environment preset applies after map settings.
A title screen adds the stock menu and flow. Training requires that screen
and supports a fresh retry without ordinary campaign slots.

[ProjectSystems](../../engine/src/sim/data/game_manifest.cpp) defaults all
switches off. Unknown names inside `systems` and non-boolean values fail
validation. Enable a system when the corresponding data is in place.

| Switch | Required switches | Content and example |
|---|---|---|
| `stats` | None | [Stat definitions](../../games/chapel/data/stats/records.json), formulas, progression, current values and modifiers |
| `statuses` | stats | [Timed effects](../../engine/src/rpg/stats/status.hpp) applied to actors with stat blocks |
| `combat` | stats | Abilities, combat rules, factions, hurtboxes and projectile definitions. See [slots](../PROJECT_RUNTIME.md#combat-and-action-slots). |
| `actors` | combat | [Enemies and companions](../PROJECT_RUNTIME.md#enemies-and-companions), brains, party, steering and population |
| `skills` | stats | [Prerequisite tree](../PROJECT_RUNTIME.md#optional-skills). Game code offers and spends points. |
| `reputation` | None | [Standing and companions](../PROJECT_RUNTIME.md#reputation-and-companions), separate from temporary hostility |
| `crafting` | None | [Recipes and gathering](../PROJECT_RUNTIME.md#crafting-and-gathering) use item definitions and inventory |

A switch without dependencies can still require valid records.
[Personal mounts](../PROJECT_RUNTIME.md#personal-mounts) use components,
linked sheets and identity. They have no `systems.mounts` switch.
The [compatibility examples](../PROJECT_RUNTIME.md#module-compatibility-and-save-conversion)
show how to retire an optional system while retaining other progress.

### Items and stats

A [record file](../../templates/project/data/items/items.json) is a JSON
object keyed by stable ID. `hi_potion` has `"base": "potion"` and overrides
the name and value. Edit the base when a whole family should change.
Give a variant its own ID when both must exist. Keep translated display
names out of identifiers. The [record database](../../engine/src/sim/data/record_db.cpp)
loads the files, resolves bases and rejects missing or cyclic references.
[Typed registration](../../engine/src/rpg/records.hpp) tells the engine
what each folder means. A typed `Ref<T>` links definitions without storing
a mutable entity pointer.

[Stats](../../engine/src/rpg/stats/stats.hpp) separate definitions from a
character's values. Trace derived attributes through the [formula parser](../../engine/src/rpg/stats/formula.cpp)
before changing a base value. Equipment, statuses and skills can all
change the result. Verify the value after unequipping, expiry and reload.
For a purchase or recipe, use the [inventory exchange](../../engine/src/rpg/items/exchange.hpp).
It stages input removal before checking capacity for outputs. Handle
`Missing` and `NoRoom` separately. Only grant story credit on `Applied`.
Test the last free slot, a full purse, repeat purchases and a partial stack.

## Design an attack or an evasion

The concrete values below come from [the Chapel abilities](../../games/chapel/data/abilities/records.json).
Sedge's `Abilities.known` lists `thrust lance dodge`. The bindings pair an
**action** with a known **ability ID**. In this project `attack` selects
`thrust`, `tab_next` selects `lance` and `dodge` selects `dodge`. The input
binding chooses the physical key. Change the action mapping to rebind a
key and the ability definition to change what happens.

* Thrust waits 0.2 seconds, has a 0.1 second active window and 0.1 second
  recovery. Its area is offset from the actor. Its cancellation list
  permits dodge. [AbilitySystem](../../engine/src/rpg/abilities/abilities.cpp)
  moves a cast through Startup, Active and Recovery and enforces cooldowns.
* Lance uses `inputAim` set to `cursor` and the `light` projectile.
  Compare the [projectile](../../games/chapel/data/projectiles/records.json)
  to the actor's pose. A controller or missing pointer needs a fallback.
  Exercise both input paths and check the target under different camera
  sizes. Inspect the [guardian tests](../../tests/render/guardian_test.cpp).
* Dodge combines `dodge dash`, `pose` aim, zero startup, 0.15 seconds
  active time, speed 150, dash time 0.15 and cooldown 0.55. At 60 Hz
  that active duration is nine ticks. Motion, invulnerability, clip
  and recovery are separate choices. The [damage system](../../engine/src/rpg/combat/damage.cpp)
  and [hitboxes](../../engine/src/rpg/combat/hitboxes.cpp) decide contact.
  A playing clip alone gives no protection.

**Try a short sidestep.** In the copy, change only the `dodge` record in
`data/abilities/records.json`. Set `inputAim` to `move`, `dashSpeed` to
100 and `dashTime` to 0.10. Keep `active` at 0.15 for the first experiment.
Validate, restart, hold a direction and tap K. Compare it with a stationary
press. `move` falls back to facing. `evade` instead falls back away from
facing. `pose` follows the visible facing. For both a roll and a sidestep,
give them separate IDs, add each to `known` and to the appropriate
`cancelInto` lists, then bind distinct actions or select a loadout in
game code. A roll needs authored frames and a matching clip. A new rule
such as stamina-dependent distance may need native policy.

[Attack warnings](../../engine/src/app/attack_warning.cpp) project dangers
from attack intent. [Combat feedback](../../engine/src/app/combat_feedback.cpp)
connects events to presentation. Test timing with reduced motion as well
as default feedback. Reliable circles and lines let someone avoid the
attack even when sound or camera shake is disabled.

### Opponents and movement

An [enemy definition](../../games/chapel/data/enemies/records.json)
connects a prefab to rules. A [brain](../../engine/src/rpg/ai/brain.cpp)
chooses behaviour using perception, distance and available abilities.
Trace a stuck enemy through [navigation cells](../../engine/src/rpg/ai/nav_grid.cpp),
[path search](../../engine/src/rpg/ai/pathfinding.cpp), [steering](../../engine/src/rpg/ai/steering.cpp)
and finally collision. A walkable target may still have an obstructed
approach. Check height, footprint and destination occupancy separately.
The [party layer](../../engine/src/rpg/party/party.hpp) deals with leaders
and followers. Save a stable member identity before switching leaders.

## Lua, Ink and quest data

* A `Script` component points to a file. Its instance gets an environment.
  Keep per-instance variables there. Use `world.flag`, `world.set_flag`,
  `world.get`, `world.set` and `world.add` for named world data. Keep IDs
  unique across the campaign. Table globals alone cannot represent saved
  progress.
* The [host](../../engine/src/script/script_host.cpp) installs instances,
  calls `on_spawn` and schedules `on_update(self, dt)`. Hooks also include
  `on_event`, `on_trigger_enter`, `on_interact`, `on_reload` and `on_destroy`.
  After a wait, use `entity:valid()` before reading a retained handle.
  Cleanup must finish without waiting. To retain script-local state on a
  development reload, initialize it with `value = value or default`.
* [The Lua prelude](../../engine/src/script/script_api.cpp) defines
  `find`, `spawn`, position, teleport, component access, `input.down`,
  `input.pressed`, `events.emit`, `audio.play`, `locale`, `tr` and
  `scene.change`. `wait` measures seconds and `wait_steps` counts ticks.
  `wait_until` polls a condition. `say` waits for confirm unless given
  a duration. Read [RPG bindings](../../engine/src/script/script_api_rpg.cpp)
  before assuming a native method is exposed in Lua.
* [LuaRuntime](../../engine/src/script/lua_runtime.cpp) limits execution
  and opens selected libraries. Keep file access, native extensions and
  expensive work in trusted host code. Native modules execute with the
  application's privileges. Only open projects and run tools you trust.
* Write dialogue in Ink, compile it and keep the compiled output with
  the source. [NPC records](../../games/chapel/data/npcs/records.json)
  select the compiled story and knot. Match `EXTERNAL` declarations to
  registered functions. Branch on a stable outcome before granting an
  item. Give the player a way back after declining an offer.
* In the editor, follow the [record, actor, quest and timeline workflows](authoring.md).
  For a concrete second route with an alternative to combat, copy the
  [Reed Road files](../../tests/fixtures/designer/reeds) over a fresh
  copy of `games/sample` and follow the [walkthrough](../DESIGNER_WALKTHROUGH.md).

## Map changes and recovery

The [world experiment](../WORLD_SCALE.md) chose one active finite map.
A warp names a destination and a spawn. Verify both ends with the cook
tool. On departure the world remembers persistent changes, and arrival
restores destination changes and places the party. Use a unique persistent
ID for a chest that should stay open. Visit, loot, leave, return, save,
restart and revisit. A test that only reloads the same map misses part of
the lifecycle.

For a predictable exit, a native system can call `prepareTravel`, poll
`travelState()` and call `queuePreparedTravel` only when Ready. The
[next step](../../engine/src/app/prepared_travel.cpp) activates the queued
destination. Only one request fits. Cancel it if the destination changes.
Ordinary [travel](../../engine/src/app/engine_travel.cpp) can instead start
a fade. Acceptance of a deferred request does not prove arrival. Verify
the final map and spawn before advancing a dependent story event.

[Save assembly](../../engine/src/app/save_game.cpp) joins world data,
party and encounter state. [Campaign storage](../../engine/src/rpg/save/campaign.cpp)
uses a primary and two backup generations with profile and version
checks. Continue tries playable candidates. When changing records, use a
copy of real saves and the [migration procedure](../PROJECT_RUNTIME.md#save-and-reload-boundaries).
Keep the originals. Preserve stable IDs, verify incompatible saves fail
without changing current progress, and verify recovery with a damaged
primary. A saved campaign restores game state. [A replay](tools.md#playtest-reports)
re-executes input and checks selected states against matching content.
