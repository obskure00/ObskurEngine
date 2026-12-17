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

Choose New game with Return. Use WASD to move, E to interact and Return to advance dialogue.
Ask Mira for directions or accept her quest. Oda sells potions in the market until 18:00
and walks to the inn in the evening. Visit the save point or use Escape to open the pause menu.
Hold confirm or press Backspace to skip a cutscene.

Walk right with D to enter the crypt. Open the chest at the entrance, use the lever and
strike each slime twice with J. The guardian changes phase after two hits. Land two more
and return left with A to report to Mira. Use K to drink a potion. If you die, Continue
loads the most recent slot, including the autosave made on entering the crypt.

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
