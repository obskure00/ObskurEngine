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

## The Reed Road

This M24.5 exercise adds a town quest with two solutions to a fresh copy
of The Hollow Bell. A second designer should run both routes, correct a
reference and return the edited content. Allow about ten minutes after
building the development player. No Inky or Tiled installation is needed.

### Prepare a copy on Windows

Use PowerShell at the repository root on an up-to-date `main` that includes M24.5.
Keep any existing work on its own branch. If you have local changes, use a
separate checkout. These commands use the MinGW development preset and
Python 3.8 or newer. The first copy fails safely if the destination exists.
For another attempt choose a new directory name throughout.

```powershell
cmake --preset windows-mingw-dev
cmake --build --preset windows-mingw-dev --target obskur_player obskur_cook
$bin = ".\build\windows-mingw-dev\bin"
python -c "from shutil import copytree; copytree('games/sample','build/reed-road'); copytree('tests/fixtures/designer/reeds','build/reed-road',dirs_exist_ok=True)"
& "$bin\obskur_cook.exe" validate build/reed-road
```

Look for zero errors and zero warnings. On Linux or macOS build the
corresponding dev preset, run the same copy command with `python3` and
substitute that preset's binaries below. Keep preferences outside the game.

### How to build the encounter

The [eight content files](../tests/fixtures/designer/reeds) are a working
example. Here is how to build a variation in your own project.

1. Add Nera to `data/npcs/reeds.json`. Set `story` to `reeds.ink.json`
   and `knot` to `nera`. In Tiled duplicate Mira on the town Entities
   layer, name the new point `nera` and set `Npc.def` to `nera`. The
   example places her at (28, 109) and keeps the existing NPCs.
2. In **Database → Form**, create a `QuestDef` called `reeds` with
   `stages` set to `road` and `rewards` to `flag reeds.done`. Add a
   `QuestStageDef` called `reeds.road`, enable **any** and set its
   objectives to `defeat slime; flag reeds.truce`. Either condition
   completes the quest. The example adds quoted journal text to each.
3. In [reeds.ink](../tests/fixtures/designer/reeds/reeds.ink), the first
   answer starts the quest. The second checks for a potion before it starts
   the quest, removes one potion and sets `reeds.truce`. Without a potion
   Nera points to Oda and leaves the quest inactive. If you edit the Ink,
   export it again. The supplied JSON is already compiled.
4. Add a zero-value key item `reed_pin` and put it first in the market's
   stock, conditional on `reeds.done`. The stock string below keeps Oda's
   original potions. The pin has one unit and never restocks.

### Find and fix the reference

```powershell
& "$bin\obskur_player.exe" build/reed-road --engine-assets assets --resolution 1280x720 --pref-path build/reed-peace
```

1. Choose **New game** and press Backspace to skip the introduction.
   Press **F1**, open **Database** and enlarge the window. In **Form**,
   select `ItemDef` and `reed_pin`. Write your own short description.
   Keep the ID unchanged so the other files still refer to it.
2. Select `ShopDef` and `market`. Change only the first word of **stock**
   from `reed_pin` to `missing_pin`. Click **Save**. Validation should
   refuse the save and name the missing item in `data/shops/records.json`.
3. Switch to **Table** and another type such as `ItemDef`. In the
   **Validation** list click **Open form** beside the error. Check that
   the editor returns to `ShopDef` / `market`. Restore **stock** to
   the single line below and **Save**. The error should disappear.

```text
reed_pin x1 if flag:reeds.done restock never, potion x4 restock 1d
```

**Quest flow** can preview Nera with `{"item.potion":1}` as the sample
world. That preview leaves the running game's inventory unchanged. Use
the live player for the following checks.

### Try both routes

To speak to an NPC from anywhere in town, open **F1 → Console**, type
the slash command in the Lua input box, press Return and close F1. Return
finishes a line or advances it. Use the arrow keys to select a reply.

**Peaceful route**

1. Run `/talk nera` and offer a potion before buying one. She should send
   you to Oda. Run `/talk oda`. The first item should be a potion, with
   no pin available yet.
2. Press Down to focus **Trade**, then Return once to buy a potion for
   five gold. Backspace closes the shop. Run `/talk nera` again, select
   **Offer a potion instead** and finish the conversation.
3. Run `/talk oda` again. The first item should now be `reed_pin` at
   zero gold. Trade twice. The second attempt should be unavailable.
   Check that you have one pin. Close the player.

**Combat route**

```powershell
& "$bin\obskur_player.exe" build/reed-road --engine-assets assets --resolution 1280x720 --pref-path build/reed-fight
```

1. Choose **New game**, skip the introduction, run `/talk nera` and
   choose **I'll fight a slime in the crypt**. Finish the dialogue.
2. Hold D to enter the crypt. Move right to the slimes. Press R to cleave
   or tap J twice at least 0.2 seconds apart. Defeat at least one slime.
   You can leave the guardian alone.
3. Use `/warp maps/town.tmj start` to return to town. Run `/talk oda` and
   check that you can claim the same free pin exactly once. Close the player.

### Return content only

Run validation again. If it passes, the Python snippet below collects
only the eight exercise files, including your edited description. It
creates a new archive and refuses to overwrite an existing one.

```powershell
& "$bin\obskur_cook.exe" validate build/reed-road
if ($LASTEXITCODE -ne 0) { throw "Fix validation errors first" }
@'
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED
root = Path("build/reed-road")
files = ["maps/town.tmj", "reeds.ink", "reeds.ink.json", "data/shops/records.json"]
files += [f"data/{kind}/reeds.json" for kind in ("npcs", "items", "quests", "quest_stages")]
with ZipFile("build/reed-review.zip", "x", ZIP_DEFLATED) as archive:
    for name in files:
        archive.write(root / name, name)
'@ | python -
```

Return `build/reed-review.zip` with a short note about the form that opened,
the two routes and whether Oda gave a second pin. Include the commit from
`git rev-parse --short HEAD` and report any step that needed help. The
archive excludes builds, preferences, saves and engine code.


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

Expect exit code zero and **Playtest matched 15 hashes** through death,
Continue, both map changes and credits. In PowerShell, check `$LASTEXITCODE`
immediately after the player exits. A short run, closing the window during
verification, or a mismatch returns failure. For a new recording, read
`input.steps` from its JSON and use that number for `--steps`. A frame
limit measures rendered frames and can stop before the last fixed tick.

Use the development player. It checks that each checkpoint is a unique
pair of unsigned integers with a step between 1 and `input.steps`.
Every multiple of 60 and the final step must be present. Additional
checkpoints within the recording are verified as well. If the recording
is rejected, check the path and regenerate it with F8 in the matching build.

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
