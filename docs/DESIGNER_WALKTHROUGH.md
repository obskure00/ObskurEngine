# The Hollow Bell

Run these commands from the repository root. The dev preset includes the editor and Lua.
Use a scratch copy so the sample stays suitable for replay tests.

```sh
cmake --preset linux-gcc-dev
cmake --build --preset linux-gcc-dev --target obskur_player obskur_cook
bin=build/linux-gcc-dev/bin
cp -R games/sample build/my-bell
"$bin/obskur_player" build/my-bell --pref-path build/my-bell-prefs
```

On macOS use `macos-clang-dev`. On Windows use `windows-msvc-dev` and the corresponding
executable directory. The checked-in story is already compiled.

## Play the sample

Start version 2.0 with a fresh preference directory. Earlier slots lack the party identity
and combat bindings required by this project. Keep those saves with the version that wrote them.

Choose New game with Return. Use WASD to move, E to interact and Return to advance dialogue.
Ask Mira for directions or accept her quest. Oda sells potions in the market until 18:00
and walks to the inn in the evening. Visit the save point or use Escape to open the pause menu.
Hold confirm or press Backspace to skip a cutscene.

Walk right with D to enter the crypt. Open the chest at the entrance, use the lever and
stand between the slimes. Tap J twice for Strike or R once for Cleave. Each attack hits
all hostile targets within 22 units. Leave at least 0.2 seconds between strikes or 0.5
seconds between cleaves. K drinks a potion. If you die, Continue loads the most recent
slot, including the autosave made on entering the crypt.

Approach the guardian after both slimes fall. It stays sealed during the bell scene.
Four strikes or two cleaves defeat it. At half health it switches from Bite to Fury.
Return left with A and report to Mira for one bell and the credits.

### Change the fight

The two Slime points and Guardian point use spawner prefabs. Each rolls a one-member
encounter from `data/encounters`. Edit health and phase thresholds in `data/enemies`,
AI choices in `data/brains` and attack timing in `data/abilities`. The actors stand still
and use timed areas with placeholder sprites. Strike deals 6 and Cleave deals 12 after
defence. Slimes have 12 HP and the guardian has 24. Enemy attacks deal 5 against 30 HP.

The quest listens for the guardian defeat event. Lua handles the two-slime seal,
camera, tint and sprite removal. If you change the number of slimes, update the seal in
`scripts/enemy.lua` too. Cleared spawners persist. Loading a checkpoint resets surviving
enemies to full health. See [runtime save boundaries](PROJECT_RUNTIME.md#save-and-reload-boundaries).

## Add a quest while the game is running

Start a fresh game and stay in town. Leave the player open. Work in `build/my-bell`.
The goal is to meet a courier, take a shortcut and receive a seal for collecting the key.

1. Copy `tests/fixtures/designer/return.ink` and `return.ink.json` into the project root.
   The courier's line calls `start_quest("delivery")`. When editing the source, regenerate
   the JSON with `obskur_cook ink --inklecate /path/to/inklecate build/my-bell`
   using inklecate 1.2.1. Start a new conversation to pick up the change.
2. Add the following files. Each row is a complete JSON document. The database and the
   player watch the data folders.

| File | Contents |
| --- | --- |
| `data/items/extra.json` | `{"seal":{"category":"key"}}` |
| `data/quest_stages/extra.json` | `{"delivery.deliver":{"objectives":"collect key"}}` |
| `data/quests/extra.json` | `{"delivery":{"name":"A delivery","stages":"deliver","rewards":"seal 1"}}` |
| `data/npcs/extra.json` | `{"courier":{"name":"Courier","story":"return.ink.json","knot":"courier"}}` |

3. In a second terminal run `build/linux-gcc-dev/bin/obskur_cook tiled-project --project build/my-bell build/my-bell/sample.tiled-project`.
   Open the resulting project in Tiled 1.12 and open `maps/town.tmj`. Duplicate Mira
   on the object layer. Keep the class `Npc`, name the point `courier`, set its position
   to (52, 119) and choose `courier` for `Npc.def`. Leave the story and knot overrides blank.
4. Duplicate the crypt door. Keep class `Warp`, name it `shortcut`, move it to (32, 80)
   and keep `targetMap` set to `crypt.tmj` and `targetSpawn` to `start`. The map path
   is relative to the town map. Save. The project extension adds **Check warp targets**
   under Map when project extensions are enabled. Check the Tiled console for the destination.
5. In the running player press F1 and enable RPG. Use Dialogue to start the courier's
   knot or run `/talk courier courier` in Console. Return to the game and finish the
   conversation. The Quests panel should now show delivery at deliver.
6. Walk onto the shortcut or run `/teleport 32 80`. Press E by the crypt entrance to
   collect the key. Inspect the inventory for the seal and check the completed journal entry.
   Run `build/linux-gcc-dev/bin/obskur_cook validate build/my-bell`. Temporarily changing
   the reward to an unknown item should give a diagnostic naming the quest file.

The render test named *designer adds a quest, NPC, Ink, item and warp to a running sample*
performs these file edits on a temporary copy and checks the inventory on the same player instance.

## Debugging and playtest reports

In a development build try `/time 18`, `/give potion 2`, `/level 5`, `/god on`,
`/stage crypt search`, `/set crypt.lever true`, `/warp maps/crypt.tmj start`,
`/teleport 106 54` or `/killall`. These commands change the current game. Use a separate
preference directory for experiments. F5 saves a development checkpoint and F9 restores it.

F8 writes `playtest/{save.json,replay.json,session.log,screen.png}` under the preference
directory. Start the same project at a fresh title screen to use Replay in the RPG panel.
The recording contains input actions, a hash every 60 steps and a final hash. Console edits,
changes to files and pre-existing saves are external inputs. Reproduce those separately.
To run the committed capture against the unmodified sample, choose a fresh preference path.

```sh
build/linux-gcc-dev/bin/obskur_player games/sample --hidden --mute \
  --pref-path build/replay-prefs --playtest-replay tests/fixtures/playtest/hollow_bell.json --steps 880
```

The expected result is 15 matching hashes through death, Continue, both map changes and credits.

### Replay changes in version 2.0

The file at `tests/fixtures/playtest/hollow_bell.json` now records the Strike route.
For version 1.0 use the player, sample and recording together from commit `e483772`.
[Playtest hashes](../engine/src/app/playtest.cpp) combine scene state with serialized
save data. All 15 values change because the hero now saves party identity, abilities,
combat components and a status collection. The table lists additional changes.

| Input steps | What the new recording captures |
|---|---|
| 60 | First trip out of town with the new hero and party leader key. |
| 120 | Crypt spawners have rolled encounters, advancing the random stream and adding actor bodies. |
| 180, 240 | Slime attacks use timed Bite casts, contact with bodies and damage numbers. |
| 300, 360, 420, 480 | Six bites have ended the first attempt. The paused state repeats from 300, previously from 360. |
| 540 | Continue moved from 556 to 488. The restored player has collected the key and used the lever. |
| 600 | Two strikes have cleared both slimes. The camera follows the still-sealed guardian. |
| 660 | The introduction has finished. The guardian can fight and the player is about to attack. |
| 720 | Four spaced strikes have triggered Rage and defeated the guardian. The quest advances to report. |
| 780 | The hero walks back past cleared spawners with the new encounter and quest state. |
| 840 | Back in town with the party, cooldown history and persistent crypt progress. |
| 880 | Mira has awarded one bell and credits are open. |

The shorter wait on the death screen leaves 68 additional steps for attack timing.
The [route test](../tests/render/slice_test.cpp) also records and replays a 892-step
Cleave run. It checks casts, damage, kills, phase, quest stages and reward directly.
