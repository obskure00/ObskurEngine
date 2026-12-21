# Project runtime ownership

The [M13 demo](../apps/demos/demo_m13/main.cpp) builds its own definitions, installs fixed-step callbacks and keeps the objects that listen for gameplay events alive. A stock project starts through [startProject](../engine/src/app/game_project.cpp). Its optional [GameFlow](../engine/src/app/game_flow.cpp) handles the title screen, menus and inventory. Projects without a title screen can use the same stat and status ticks.

## Try it

[The Hollow Bell 2.0](DESIGNER_WALKTHROUGH.md) enables stats, statuses, combat and actors. For a startup experiment in a scratch copy of `games/sample`, replace the existing `systems` member in `game.json` with this smaller configuration.

```json
"systems": {
  "stats": true,
  "statuses": true
}
```

Run `obskur_cook validate <copy>` and then `obskur_player <copy>`. The sample already has stat records. Enabling effects gives each starting player a status collection. It does not apply an effect by itself. To check the dependency diagnostic, set `stats` to false and repeat validation. Expect `systems.statuses requires systems.stats`. Restore the original four flags before playing the crypt. Its encounters need combat and actors.

All system flags default to false. Omit the section for an existing game that supplies its own ticks. The title flow still gives legacy projects inventory and a stat block when records permit. No manifest migration is required. Unknown names inside `systems` and non-boolean flag values are errors.

## Optional skills

Add `"skills": true` alongside `"stats": true` in the manifest's `systems` object.
Skills work without combat, actors, statuses or a title screen. Copy the
[three-node example](../tests/fixtures/skills/data/skills/tree.json) into
`data/skills/tree.json` in a scratch copy of the sample. Run `obskur_cook validate <copy>`.
Each skill has a stable ID, an existing stat and a positive flat bonus. Cost defaults to
one whole point. Separate prerequisite IDs with spaces. All must be learned.
Validation rejects an empty tree, unknown stats, duplicate or missing prerequisites,
cycles and nonpositive or fractional costs.

The game chooses how and when to offer purchases. Include
[`rpg/stats/skills.hpp`](../engine/src/rpg/stats/skills.hpp) in native code and use
the character's `rpg::Stats::block`. For example, with a fresh level-one character
and the default progression, four levels buy all three nodes.

```cpp
if (const auto* tree = engine.skills()) {
    block.addExperience(400, obskur::rpg::Progression{});
    for (auto id : {"aim", "vigor", "mastery"}) {
        if (tree->learn(block, id) != obskur::rpg::SkillResult::Changed) break;
    }
}
```

Check `available(block)` for remaining points and `learned(block, id)` for ownership.
One point accrues per level above one. Each skill may be purchased once.
`refund(block, "aim")` returns `Required` while mastery is learned. Refund mastery
first to recover its two points. Refunds affect only that skill's modifier.
Increasing a resource maximum grants no healing. Decreasing it clamps the current
value to the new maximum. Refund before reducing level below the spent budget.
The native API leaves menus, controls and scripting bindings to the game.

### Definitions and saves

Register built-in flags and their dependencies together in the
[manifest table](../engine/src/sim/data/game_manifest.cpp), register the record
folder in [RPG records](../engine/src/rpg/records.cpp) and build enabled definitions
in [ProjectRuntime](../engine/src/rpg/project_runtime.cpp). Cook, startup, live
reload and save restoration share these checks. Reacquire `engine.skills()` after a
reload or scene change. A live edit that invalidates a purchase or changes its
bonus is rejected. New stat definitions may require a restart for existing actors.

Each party member owns an optional `modules` object keyed by feature name.
`modules.skills` contains learned IDs in purchase order. The engine reserves the
`modules.skills/` modifier source prefix. Saves omit those modifiers from `mods`
and rebuild them once from the current definitions. A legacy actor without the
namespace starts with no skills and all points for its saved level available.
Unknown modules, disabled skills with saved purchases, duplicates, missing prerequisites
and overspending fail before replacing the live party. To remove skills, keep backups,
refund every purchase on every member and resave each slot with skills enabled.
Then turn off the flag and remove the records. Re-enable the original definitions
to load older backups. The engine checks consistency on slot writes, so invalid
purchases from custom native changes must be corrected first.

## Reputation and companions

Set `"reputation": true` in `systems` and supply at least one faction in
`data/factions`. Reputation works independently of stats, actors and combat.
Each campaign starts at zero standing per faction. Call
`engine.changeStanding("guild", 10)` when the game resolves a decision.
The delta is an integer. Values saturate at −100 and 100. An unknown faction
or disabled module returns false. Read the score with
`engine.reputation()->standing(engine.world(), "guild")` after checking the
module pointer. An unknown faction gives an empty optional.

A rule in `data/standing_rules` defines an inclusive minimum. This example
assumes a faction named `guild`, a party member with key `sedge` and a
[regional visitor](ARCHITECTURE.md#cross-region-behaviour) named `ferryman`.

```json
{
  "welcome": {
    "faction": "guild", "minimum": 0, "visitor": "ferryman",
    "companion": "sedge", "approval": "We made peace.", "objection": "That was their pay!"
  },
  "endorsed": { "faction": "guild", "minimum": 10 }
}
```

| Consumer | How to use the same condition |
|---|---|
| Ink | Declare `EXTERNAL flag(key)` and call `flag("modules.reputation.met.endorsed")`. The enabled module also provides `standing(faction)` and `change_standing(faction, amount)`. |
| Vendor | Use `blade x1 if flag:modules.reputation.met.endorsed` in shop stock. This gates buying the blade. Selling follows ordinary shop rules. |
| Quest | Use `flag modules.reputation.met.endorsed` as a stage objective. The tracker rechecks on changes. A finished stage stays finished. |
| Companion | When the threshold changes, the current party member with the matching stable key speaks the new line. Read `reaction(world, "sedge")` after travel or load. Loading does not replay the bark. |
| Regional NPC | Below the threshold, the visitor leaves after dialogue closes. Meeting it again restores the visitor at the current scheduled stop. Recruited party members keep their party roles. |

Author one rule per companion and one per visitor. Either field can be omitted.
The companion key may refer to a future recruit. A missing party member is silent.
The [ferry dispute](../tests/fixtures/reputation/dispute.ink) demonstrates two
outcomes. Paying wages grants 10. Seizing them costs 20 and sends the ferryman
away. Keep the council's `repay` knot reachable without the ferryman. It restores
30 points so the player can return to the dock, buy the blade and report back.
The game controls which decisions are available and whether they can be repeated.

Scores and derived flags use the reserved world keys `modules.reputation.score.*`
and `modules.reputation.met.*`. Use the standing API for changes. Old saves with
no keys start neutral. Inconsistent flags, invalid scores and unknown stored
rules block restore. Restore compatible rules before opening such a campaign.
Disabling reputation with saved state requires a migration.

### Temporary hostility

For a local fight, include `rpg/combat/hostility.hpp` and use
`registry.emplace_or_replace<obskur::rpg::Provoked>(guard, player)`.
Both actors can target each other through perception, hitboxes and abilities.
Other actors retain their normal faction rules. The game ends the dispute with
`registry.remove<obskur::rpg::Provoked>(guard)`. Each guard remembers one
instigator while both entities live. The component is transient and absent
from campaign saves. A fight changes standing only if the game explicitly
calls the standing API.

## Crafting and gathering

Set `"crafting": true` in `systems`. This opts into the E12 example independently
of stats, combat and reputation. Supply item records and at least one recipe or
gathering node. The [marsh fixture](../tests/fixtures/crafting) can be overlaid
on a scratch copy of `tests/projects/minimal`. Add the flag and run
`obskur_cook validate <copy>`. The fixture provides records and Ink knots.
The game places the interaction points, supplies the listener's inventory and
decides when to allow the actions.

| Record folder | Example |
|---|---|
| `data/gathering` | `{"west_bank":{"output":"reed x2","days":2},"towpath":{"output":"flax","days":1}}` |
| `data/recipes` | `{"weave":{"ingredients":"reed x2, flax","output":"basket"}}` |
| `data/shops` | `{"weaver":{"currency":"silver","stock":"basket x2 restock 1d","priceFlag":"marsh.market_day","priceFactor":0.8}}` |

Use comma-separated item IDs with optional whole positive counts. Each item may
appear once per list. The database tracks item references in both inputs and
outputs. A node ID identifies one gathering site across the campaign. Give
separate sites distinct IDs, even on different maps. A successful harvest records
the next available `clock.day` under `modules.crafting.ready.<id>`. The default
wait is one world midnight. Earlier saves without deadlines start with all sites
available. An existing deadline survives edits to the wait. Removing a harvested
node or disabling the module requires migrating saved deadlines first.

The [Ink example](../tests/fixtures/crafting/weave.ink) calls `gather(node)` and
`craft(recipe)` on the listener. Both externals return a boolean and refresh
quest objectives after success. Run knots `cut`, `pull` and `work` in that order.
For native use, include [crafting.hpp](../engine/src/rpg/items/crafting.hpp)
and check `engine.crafting()` before calling `gather(bag, engine.world(), id)`
or `craft(bag, id)`. The return codes distinguish depletion, invalid records,
missing ingredients and insufficient room. Refresh inventory-dependent quests
after native changes. Reacquire the service after live reload or save restoration.

Crafting, harvesting and shop trades use the same staged inventory exchange.
Inputs free slots before outputs are inserted. Failure preserves all stacks,
quick slots and currency. A full bag cannot start a harvest timer. The optional
merchant factor applies to both buying and selling when its flag is true.
The engine rounds once at the end of the unit price calculation. Market day
changes the basket's purchase price from 20 to 16 silver and its sale value
from 10 to 8. A reputation threshold can supply the flag when that module is
enabled. The game owns prices, node placement and recipe access. Automated
production, offline simulation and a crafting menu are outside this example.

## Personal mounts

[Millrace](../games/river/prefabs/Rider.json) opts in per player. Give a persistent
player prefab a circular Body, Sprite and these components. The asset paths
are relative to the prefab. The project can use this controller without any RPG
records, party, combat or progression systems.

```json
{
  "PlayerControl": {"turnAnimator": true, "strideClip": "run"},
  "Animator": {"sheet": "../sprites/mare.json", "clip": "ride", "direction": "E"},
  "Saddle": {"rider": "../sprites/mounted.json", "action": "interact"},
  "PersonalMount": {"id": "millrace", "foot": "../sprites/sedge.json", "summon": "quick2"}
}
```

Use a distinct stable horse ID per owner. The [animation contract](ARCHITECTURE.md#rider-and-mount)
defines the grips, mirrored poses and transition tags. The foot sheet needs a
stride in all eight directions, with the standing pose first. The controller
keeps the same player, camera target and footprint. Millrace rides at 90 units
per second with 26 units of clearance. Walking uses 65% of the configured
speed and 22 units of clearance. The parked horse is a stationary, passable
sprite with a shadow. It has no AI, inventory or second physics body.

- Stop and press **E** to dismount. The first and last checks must both find
  room. Walk with WASD. Stop within 20 world units on level ground and tap
  **E** again to ride. Obstructions and low arches can prevent remounting.
- Stop and press **2** (right stick click) on foot to call the horse, even
  across regions. This moves the existing horse to the first clear spot
  among four nearby candidates. If none fits, its previous location holds.
  The game chooses the action names. Check `Saddle.blocked` after a request.
- Set the Tiled map boolean `indoor` or `noRiding` to keep mounts outside.
  Enter on foot. Travel checks the destination before replacing the map.
  A saddle transition also blocks travel. Author clear mounted arrival points.
- Portable saves carry the horse ID, assets, parking map, foot coordinates,
  direction and riding dimensions on the owner. During dismount the last
  committed pose is riding. Remount commits on a successful approach.
  Loading reconstructs the horse only on its parking map. Lost map references
  and duplicate saved horse IDs reject the load. Start a fresh River run to
  opt in when coming from a save with only the paired animation.

This subset supports the stock directional `PlayerControl`. Mounted combat,
`PlayerController` action buffering, riding AI and a stable of selectable
horses are outside this contract. For an animation-only preview omit
`PersonalMount` to keep the stationary paired pose.

## Module compatibility and save conversion

The [cook test](../tests/unit/tools/validate_project_test.cpp) validates two
projects. [Courtyard](../games/courtyard/game.json) leaves every optional
system off. The [guild trial](../tests/fixtures/modules/game.json) enables
stats, skills, reputation and crafting. Its player owns a personal mount.
It has no combat, actor AI or status runtime. Skills require stats. Removing
that dependency alone makes validation fail.

Run the compatibility cases from the repository root after building both
test binaries. Substitute the build directory for your preset.

```sh
ctest --test-dir build/windows-mingw-dev -R "module compatibility" --output-on-failure
```

The [shared setup](../tests/support/module_project.hpp) stages River, the sample
stat sheet, the marsh recipes and skill tree, then overlays the guild manifest
and rules in a temporary folder. The [native test](../tests/render/modules_test.cpp)
binds a one-time job to the first quick action. This binding is local to the
test. Both games record 60 ticks of identical controls. A fresh engine reads
the input file, replays it, and compares the simulation hash and full save
payload with that game's original run. A second restart loads the slot twice.
The guild member retains level 5, Aim, 10 standing, endorsement, one woven
basket, depleted gathering sites and the same parked mare.

### Retire a feature in a game with existing saves

1. Preserve a working build and a copy of each profile, including autosaves
   and backups. Identify quest conditions, dialogue, scripts, shops, input
   bindings and UI that read the feature. Decide what those consumers should
   do after conversion. Keep the old assets and records available to the
   converter.
2. Use the old build on a copy. Load a known slot, check which generation
   loaded and apply the game's conversion policy to each affected party
   member or world. The test demonstrates these policies one at a time.

| Feature | Change in the old runtime | Change in the new project |
|---|---|---|
| Skills | Refund dependent nodes before prerequisites with `SkillTree::refund`. Verify level, base values and resources. | Disable `systems.skills`. Keep stats if another system uses them. |
| Reputation | Resolve decisions that depend on standing first. Collect the keys under `modules.reputation.`, then erase them with `WorldState::erase`. This removes scores, flags and reactions. | Disable `systems.reputation`. Retain factions needed by combat. |
| Crafting | Decide how to handle remaining materials and crafted goods. Clear `modules.crafting.ready.` keys if retiring the sites permanently. Restoring sites later will allow immediate gathering. | Disable `systems.crafting`. Keep definitions for retained items and currencies. |
| Personal mount | Dismount safely, finish the animation and check `anim::onFoot`. Remove `PersonalMount` and `Saddle` from that owner. Keep the walking sheet, controls and body. | Use an on-foot prefab such as [Walker](../tests/fixtures/modules/prefabs/Walker.json). New prefab defaults alone do not rewrite a saved actor. |

3. Take an `Engine::saveData()` snapshot of the converted state. In a separate
   instance running the updated project, use `restoreData()` to preflight that
   snapshot. Write a new slot with `saveSlot()` and reload it with `loadSlot()`.
   These APIs maintain the slot envelope and checksum. Avoid hand editing
   files. A slot load may recover an older backup, so check the loaded progress.
4. Revalidate the project and replay its routes. Verify unrelated features,
   inventory and region state before distributing converted saves. Keep
   originals available for rollback. This is a game-specific conversion
   example, with no automatic bulk migration of profiles or old replays.

## Startup errors

Pass the folder containing `game.json`, relative to the current working directory or as an absolute path. A missing, unreadable or invalid manifest stops the player before it opens a window. Errors discovered later, such as a missing start map, can still open a window briefly. Both stock and native players return 1 for these failures. A normal close or a successful run with `--steps` returns 0.

For example, from a Windows checkout with a MinGW development build, check the project path and process result in PowerShell.

```powershell
Test-Path .\games\river\game.json
& .\build\windows-mingw-dev\bin\obskur_player.exe games/river --engine-assets assets --steps 2 --hidden
$LASTEXITCODE
```

A custom `obskurMain` can log its diagnostic and return a descriptor with `startupFailed` set. A native `start` or `sceneReady` hook can log its reason, call `engine.failStartup()` and return. Hosts that invoke the hook manually must check `engine.startupFailed()` immediately afterward. A failed hook prevents entry into the frame loop. A failed `start` also prevents project loading and the `sceneReady` callback.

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

## Enemies and companions

Set `"actors": true` alongside `"combat": true` and `"stats": true` in the systems object. The player needs a PlayerController and a declared Faction. In the combat example above, add the following records for an encounter with one boss.

| JSON file | Example contents |
|---|---|
| `data/brains/watch.json` | `{"guard":{"calm":"guard","abilities":"cast 1","attackRange":80},"rage":{"abilities":"cast 1","attackRange":100,"strafeTime":0.1},"escort":{"combat":"none"}}` |
| `data/enemies/watch.json` | `{"warden":{"faction":"foe","brain":"guard","stats":"hp 40, mp 30","boss":true,"phases":"0.5 rage"}}` |
| `data/encounters/watch.json` | `{"watch":{"enemies":"warden 1","min":1,"max":1}}` |
| `prefabs/Watch.json` | `{"components":{"Spawner":{"encounter":"watch"}}}` |
| `prefabs/Mate.json` | `{"components":{"Body":{},"PartyMember":{"brain":"escort","spacing":10}}}` |

Place a Watch and a Mate point on the start map's Entities layer. The example uses bare actors for testing. Add a Sprite to Mate and give the enemy a `prefab` with art for a visible encounter. Clip-driven melee enemies need an Animator with the matching clips and hit slices. The sample instead uses timed area effects. An enemy learns the abilities of its starting brain and all phase brains. The boss bar uses the engaged boss's current health. Scaled encounters read the leader's level. Loot uses the project's item library.

The engine joins the starting player first. Each map's PartyMember actors join in entity order. Companions without their own Faction inherit the leader's. The Party assigns the leader and followers. Perception runs before brains. A map change replaces the navigation grid and sight blockers, clears stale party paths and targets, and keeps scene-wide callbacks installed once. The existing travel code brings followers to the destination and removes their original map instances from future visits. Removing a spawner removes its live enemies. The spawner's respawn rule controls the next visit.

A native module can include `rpg/project_runtime.hpp` and call `engine.projectActors()` from its sceneReady hook. The pointer is null when actors are off and expires on scene replacement. Access `party`, `brains`, `perception` and `enemies` through it. Register custom brain states on that instance. Reserve the scheduler names `perception`, `brains`, `footsteps`, `spawners`, `enemies`, `followers` and `steering` for the project runtime.

The [warp regression](../tests/render/travel_test.cpp) tests a guard losing sight, a boss crossing one threshold and two round trips between maps with different collision walls. Save restoration across these encounters is covered separately in M16.4.

## Save and reload boundaries

A normal slot is a checkpoint of party and world progress. The editor's in-memory quick restore also has a development snapshot path. The table describes disk slots and `Engine::restoreData`.

| System | Saved or linked by ID | Recreated on load |
|---|---|---|
| Map and world | Map path, world flags and deltas, clock, RNG state, persistent map and object IDs | Map assets, static collision, visibility walls, navigation grid and path service |
| Party and controls | Actor prefabs, positions, stable member keys and leader key | Registry handles, camera target, follower links, trails and path requests |
| Stats and effects | Base and current values, level, experience, modifiers, effect IDs, stacks, remaining duration and tick timers | Compiled stat and status definitions, including empty status collections |
| Items | Inventory stacks, currency, equipped item IDs by slot | Equipment modifiers are refreshed by slot so restoring twice cannot add a second bonus |
| Abilities and combat | Known IDs, action bindings and remaining cooldowns | Current cast, swing, temporary attack overrides, projectiles, queued hits and damage numbers end at load |
| Perception and brains | Authored behavior IDs and parameters | Targets, noise, last-known positions, current AI state and paths |
| Encounters | Persistent spawner kill and respawn state, including cleared boss encounters | Live encounters respawn under their spawner policy. Mid-fight health and phase are transient |
| Presentation and listeners | The project configuration and current records supply definitions | Scene listeners reconnect once, HUD references point at the new libraries. Dialogue and active cutscenes block normal slot writes |

### Party identity

The manifest player defaults to `player`. A map recruit defaults to the persistent map identifier and Tiled object number, separated by a slash. Recruitment marks the original object removed immediately so a save before the first warp cannot produce two copies. Set a unique `PartyMember.key` for a native recruit without a map object. Keep this key stable when renaming the actor. Disk slot writes reject empty or repeated keys. Actor-enabled saves also require a leader key matching one party member with a PlayerController. The order of the JSON array does not determine leadership.

Existing games with actors disabled keep their slot format. Experimental actor saves from before the key field lack reliable party identities. Start a new actor-enabled slot for those projects. A missing required definition or an inconsistent party causes restoration to fail during validation, before clearing the live scene. Keep the old slot and restore the missing record under its original ID.

### Editing records during play

With project stats enabled, the engine stages the complete record set on a file change. It checks parsing, references, compiled definitions and live users before replacing the published records. An invalid edit leaves the previous definitions and listeners active. Inspect `records().lastIssues()`, correct the file and save again. The poller retries after another change. Projects without these switches retain their original record loading behavior.

Compatible ability, faction, damage, brain and encounter definitions take effect through the installed services. Existing actors keep their stat blocks, effect instances and equipment modifiers until a new actor is constructed or a slot is loaded. Changes to base values do not erase saved progression. Incompatible resource changes, missing equipped or carried items, and removal of a live actor's brain, ability, enemy, projectile or spawner reference are rejected. Edit combat timing between actions because an active action still owns its current phase and timers.

Before lowering an item’s stack limit, reduce any carried stacks that exceed the proposed limit. A currency must stay in the purse and a regular item must stay in a slot. With project stats enabled, changing the storage category of a carried item or lowering its limit below a carried stack rejects the live edit. Loading also checks the stored inventory against the current definitions. To recover an older slot, restore the compatible records and adjust the inventory before editing again. Projects without stats or crafting discard missing item IDs during load, including the full balance of removed currencies.

See the [registry tests](../tests/unit/sim/data/records_test.cpp) for rejection and retry, and the [actor save and hot reload tests](../tests/render/travel_test.cpp) for the complete route.
