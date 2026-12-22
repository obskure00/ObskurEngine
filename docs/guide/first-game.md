# Build Willow Fen

[Guide](../ENGINE_GUIDE.md) · [Next — runtime](runtime.md)

Make a short exploration game with a beginning, a goal and an ending.
Walk to two flickering lamps. Each lamp brightens permanently for this
run. Once both are lit, a message announces that the ferry has arrived.
Either route works and visiting the same lamp twice cannot finish the game.

You will reuse the [starter terrain](../../templates/project/maps/start.tmj),
player and light renderer. The map chooses where the lamps stand, a prefab
defines what one lamp contains, Lua decides what happens, and a string table
supplies the text. Nothing here needs an engine rebuild after the first build.

## 1. Build from the repository root

Use Windows PowerShell with the MSYS2 **UCRT64** tools on PATH. For a first
installation, see the [toolchain setup](../../README.md#windows-with-gcc-msys2-mingw-w64).
If you already built this checkout, updating the preset is still useful
after changing commits. Keep local work on its branch. A detached HEAD is
fine for reproducing a specific revision. You can build the merged engine
from an up-to-date `main`.

```powershell
Set-Location "$HOME\Documents\ObskurEngine"
git status --short --branch
git rev-parse --short HEAD
Test-Path .\CMakePresets.json
cmake --preset windows-mingw-dev
cmake --build --preset windows-mingw-dev --target obskur_player obskur_cook
$bin = (Resolve-Path .\build\windows-mingw-dev\bin).Path
$work = Join-Path $PWD ("build\fen-" + [guid]::NewGuid().ToString("N"))
$game = Join-Path $work "willow"
$prefs = Join-Path $work "preferences"
New-Item -ItemType Directory -Path $work | Out-Null
```

Change the first line if you keep the repository elsewhere. Stop on a
build failure. Check `$LASTEXITCODE` after a native command. The preset
must exist and the build must return zero. Fetching dependencies requires
network access on a new installation. On Linux use `linux-gcc-dev` and
executables under `build/linux-gcc-dev/bin` without the `.exe` extension.
The [tools chapter](tools.md) covers the other configurations.

## 2. Create and run a clean game

```powershell
& "$bin\obskur_cook.exe" new --title "Willow Fen" $game
& "$bin\obskur_cook.exe" validate $game
& "$bin\obskur_player.exe" $game --engine-assets assets --pref-path $prefs
```

Expect zero validation errors. The player starts on a small island with a
pulsing orange light. Try WASD and approach the sign or door with E.
Close the window before editing. The game is under a unique scratch folder.
Print `$game` to find it, then open that folder in your editor. A subsequent
build cleanup could delete it. Copy your finished project outside `build`
before keeping it as a real game. Leave preferences outside the project.

The starter [manifest](../../templates/project/game.json) selects
`maps/start.tmj`, the named spawn `start`, `prefabs/Player.json` and
`scripts/start.lua`. The map's Entities layer contains an object named
`beacon` of class `Beacon`. Its class resolves to `prefabs/Beacon.json`.
We will reuse that class. Keep the player prefab as it is.

## 3. Add the ferry lamp

In Tiled open `maps/start.tmj`. On the **Entities** object layer, duplicate
the point named `beacon`. Name the new point `ferry`, keep its class
`Beacon` and set its object coordinates to X 120 and Y 104. Keep the
original at X 72 and Y 104. The names must differ. Save the map as Tiled
JSON and retain the external tilesets.

To make the same change without Tiled, use Python 3.10 or newer.
Run this once on the fresh project. It takes a new object ID from the map and advances the counter.

```powershell
@'
import json, sys
from pathlib import Path
path = Path(sys.argv[1]) / "maps/start.tmj"
doc = json.loads(path.read_text(encoding="utf-8"))
objects = next(l["objects"] for l in doc["layers"] if l["name"] == "Entities")
if any(o["name"] == "ferry" for o in objects):
    raise SystemExit("This map already has a ferry")
beacon = next(o for o in objects if o["name"] == "beacon")
objects.append(dict(beacon, id=doc["nextobjectid"], name="ferry", x=120, y=104))
doc["nextobjectid"] += 1
path.write_text(json.dumps(doc, indent=2) + "\n", encoding="utf-8")
'@ | python - $game
```

## 4. Edit four files

Replace the complete contents of each file below. Save as UTF-8.
Keep the file extensions and the exact spelling of the keys.

### `prefabs/Beacon.json`

```json
{
  "components": {
    "Light": {"color": "#79e6d2", "intensity": 0.6, "radius": 36},
    "Script": {"path": "scripts/beacon.lua"}
  }
}
```

Both lamps now share one definition. Each gets its own light component
and script environment. Script paths start at the virtual root. An image
in `prefabs/Player.json` instead uses `../sprites/player.png`, relative
to that prefab. The runtime looks in the project before engine assets.

### `strings/game.csv`

```csv
key,en,de
intro.hello,Light both lamps to call the ferry.,Entzünde beide Lichter für die Fähre.
sign.welcome,Follow the lights along the water.,Folge den Lichtern am Wasser.
door.terrace,Climb up,Hinaufklettern
fen.first,One more lamp.,Noch ein Licht.
fen.finish,The ferry is here!,Die Fähre ist da!
```

Keep the door and sign entries. The map already refers to them.
Quote cells containing commas. The first column contains stable IDs
and the remaining columns hold translations.

### `scripts/start.lua`

```lua
say("@intro.hello", 1.5)
print("fen: ready")
```

The opening line yields the start coroutine for 1.5 seconds. Other
systems continue to run. The lamps use separate callbacks below.

### `scripts/beacon.lua`

```lua
elapsed = elapsed or 0

function on_update(self, dt)
    local key = "fen." .. self:name()
    if world.flag(key) then
        self.Light.intensity = 2.0
        return
    end

    elapsed = elapsed + dt
    self.Light.intensity = 0.6 + 0.25 * math.sin(elapsed * 4)
    local player = find("Player")
    if player == nil then return end
    local x, y, z = self:position()
    local px, py, pz = player:position()
    local dx, dy = px - x, py - y
    if math.abs(pz - z) > 8 or dx * dx + dy * dy > 14 * 14 then return end

    world.set_flag(key, true)
    print("fen: lit " .. self:name())
    if world.flag("fen.beacon") and world.flag("fen.ferry") then
        world.set_flag("fen.done", true)
        print("fen: complete")
        say("@fen.finish", 3)
    else
        say("@fen.first", 1)
    end
end
```

Names are case-sensitive. The starter spawns `Player` with a capital P.
If `find` returns nil, verify that name before checking the distance.

The squared distance uses **world** coordinates. A separate height check
stops a character on another floor from activating the lamp. Setting the
flag before calling `say` is essential because it can yield. The next tick
sees the flag and avoids another activation. For a larger map, use trigger
or interaction events to avoid searching for the player from every prop.

## 5. Play and verify

```powershell
& "$bin\obskur_cook.exe" validate $game
& "$bin\obskur_player.exe" $game --engine-assets assets --pref-path $prefs
```

Walk toward the nearer blue-green glow, to the right of the starting
point. The lamp becomes steady. Walk away and return. There should still
be just one `fen: lit` line. Continue toward the second glow, further
right and down. Look for **The ferry is here!** and exactly one
`fen: complete`. The message is the ending. The example leaves control
with the player and starts fresh when relaunched. This small project
does not enable a title screen, save menu or persistent campaign.

To check your installation without moving the player, use this smoke run.
The goal stays unfinished because it supplies no movement.

```powershell
& "$bin\obskur_player.exe" $game --engine-assets assets --pref-path $prefs --hidden --mute --steps 300
$LASTEXITCODE
```

The [automated exercise](../../tests/guide_project.py) builds a separate
temporary copy from these examples, visits both lamps in each order and
checks repeated visits and the height limit. It requires Python 3.10+ and a working GL context.

```powershell
python -B tests/guide_project.py $bin
```

## 6. Make it yours

Try changing the radius to 48 in the prefab. Both lamps change together.
For a third lamp, add a uniquely named point, include its flag in the
completion condition and update the messages. If the point is unlit,
check its class, the script path and the console. A wrong name can leave
the puzzle unfinished even when validation passes. Validation cannot
infer what the two Lua strings were supposed to mean.

To turn this exercise into a larger RPG, learn the [project systems](gameplay.md)
before enabling combat. The [Reed Road walkthrough](../DESIGNER_WALKTHROUGH.md)
builds a real branching quest on a copy of the sample. The [Chapel trial](../../art/chapel/trial/README.md)
adds a room and reward in both visual styles. Use their separate working
folders so your first game remains intact.
