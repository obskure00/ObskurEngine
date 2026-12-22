# New game

A game project for ObskurEngine, made by `obskur_cook new` from the engine's
`templates/project` (ARCHITECTURE.md §16).

| Folder | What it holds |
| --- | --- |
| `game.json` | title, version, resolution, start map and spawn, player prefab, start script |
| `maps/` | Tiled maps (`.tmj`) and their tilesets; objects of the Entities layer spawn prefabs by class |
| `prefabs/` | entity prefabs: components and their fields |
| `scripts/` | Lua: per-entity scripts (`Script` component) and the start script |
| `sprites/` | images |
| `strings/` | string tables (CSV: a key column, one column per locale) |
| `data/<type>/` | game data records, one JSON object of records per file; `"base"` inherits |

Run it with the engine's prebuilt player, and check it without running:

    obskur_player path/to/game
    obskur_cook validate path/to/game

`obskur_cook validate` checks `game.json` and what it names, the maps and their object classes,
the prefabs and every file they name, that the scripts compile, the records' ids and bases, and
that every string key the game uses exists. Record types with C++ fields come with a native
module (`native/`, see `obskur_add_game_player` in the engine's `cmake/ObskurGame.cmake`).

`.github/workflows/ci.yml` runs the same checks on every push: it builds the engine's tools,
validates the project and runs it headless for 300 fixed steps.

Prefab asset paths such as `Sprite.image` start in the prefab's directory.
For example, `prefabs/Player.json` uses `../sprites/player.png`. The same
prefab loads its Lua script from the virtual root as `scripts/player.lua`.
Use the same rules when adding a sound or script to the beacon.

The workflow requests read access to repository contents and leaves no checkout
credentials for later build commands. Set `ENGINE_REF` to a reviewed engine commit
to keep the game on that revision. The template tracks `main` by default.
