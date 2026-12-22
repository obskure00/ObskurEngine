# Sedge, the reed guard

A second Classic actor for [Millrace](../courtyard/README.md#ride-around-the-chapel).
The source files open in Aseprite. The game reads the committed PNG and JSON
exports. Build the player from this revision so it understands the optional stride clip.

![Sedge running, attacking, individual equipment layers and riding in eight directions](../../tests/render/goldens/sedge.png)

Each column faces a different direction. The gold row is the active strike.
The six rows below it isolate the layers on that frame. The last four rows
use the Millrace mare with eight explicit directions. The spear stays in
Sedge’s right hand and the shield in the left. From behind, the spear
appears on screen right. From the front it appears on screen left.
When facing south, both eyes look at the camera.
The northeast shield cell is intentionally empty because the body hides it.

## Try it on Windows

From the repository root in PowerShell, with Python 3.10+ and a MinGW
development build, run this once. The preview needs no Aseprite installation.
Every launch makes a separate game in a new directory under your temp folder.

```powershell
cmake --build --preset windows-mingw-dev --target obskur_player
if ($LASTEXITCODE) { throw "Player build failed" }
$bin = ".\build\windows-mingw-dev\bin"
$proof = Join-Path $env:TEMP ("sedge-" + [guid]::NewGuid().ToString("N"))
$pack = "art/actors/sedge/export"
foreach ($pose in "run", "attack", "ride") {
    $project = Join-Path $proof $pose
    python art/actors/actor.py preview $pack $project --pose $pose
    if ($LASTEXITCODE) { break }
    & "$bin\obskur_player.exe" $project --engine-assets assets --resolution 1280x720
    if ($LASTEXITCODE) { break }
}
```

Use WASD, including diagonals. Close each window to advance. Check these three things.

1. The copper braid and green cloak turn together. Release the keys mid-stride.
   The feet settle on the ground and the last facing holds. Turn east and
   west to check that the nearer arm changes and the far gear disappears
   where the body covers it.
2. Watch the wind-up, draw, thrust and recovery. The preview loops this attack.
   The production clip plays once. The pose previews do not apply damage or switch
   between actions automatically. Only the attack preview loops while stopped.
3. Turn while riding and check that Sedge stays on the saddle. Stop on open
   ground and tap **E** to dismount. In this animation preview, Sedge stands
   still beside the mare. Press **E** again to remount and resume riding.
   Use the separate `run` preview to walk freely. For a playable dismount, walk and
   recall, try [Millrace](../../games/river) with the
   [personal mount component](../../docs/PROJECT_RUNTIME.md#personal-mounts).

For the independent handoff, record the revision, which poses you tried,
anything you needed to change and whether you added the actor without engine
edits. This checks the installation workflow separately from the automated tests.

## Export a variation

Copy `sedge/sedge.aseprite` and `sedge/mounted.aseprite` to a new source folder.
Keep the filenames. Edit the artwork in Aseprite and save both files. Changing
the cloak trim makes a useful first check. Preserve these conventions.

- **Both files** use 42 × 37 RGBA frames, 100 ms each. Keep six visible normal
  layers at full opacity, bottom to top, named `cloak`, `figure`, `armour`,
  `hair`, `spear` and `shield`. Use opaque or transparent pixels. No material
  channels are needed for this proof.
- **On foot** uses eight groups of eight frames in E, NE, N, S, SE, W, NW, SW order.
  Each group starts with four looping run frames, then four attack frames
  with repeat 1. Keep tag names such as `run_ne` and `attack_ne`. Their data
  are `1:foot_left 3:foot_right` and `2:hitbox:on 3:hitbox:off`. Indices
  start at zero inside each tag. Draw the first run frame with both feet down. Keep the 1 × 1 `pivot` at (20, 31).
- **Mounted** uses eight rows of eight frames in the same compass order.
  The first four rows ride, the next three step down and the last stands.
  Keep the 1 × 1 `pivot` at (20, 27) and `attach:saddle` at (20, 17)
  with user data `saddle`. The mare supplies timing and tags.
- **Handedness** requires separate cels for asymmetric equipment. Omit
  occluded pixels on the far arm and item. The spear arm is nearer in
  eastward views, the shield arm in westward views. Keep both in front
  when facing south and both behind the torso when facing north.

Use an Aseprite build with Lua support. Set the paths for your installation. Use a fresh output directory.
The exporter refuses to overwrite an existing one.

```powershell
$ase = "C:\Program Files\Aseprite\Aseprite.exe"
$cook = ".\build\windows-mingw-dev\bin\obskur_cook.exe"
$source = ".\my-actor"
$pack = Join-Path $env:TEMP ("actor-" + [guid]::NewGuid().ToString("N"))
python art/actors/actor.py export $source $pack --cook $cook --aseprite $ase
python art/actors/actor.py check $source $pack --cook $cook --aseprite $ase
```

Repeat the preview loop with this new `$pack` and a fresh `$proof`.
`export` uses `obskur_cook aseprite` on a copy of the foot source and the
Aseprite CLI to pack the composite, six layers and mounted poses into
8 × 8 grids. [mare.lua](mare.lua) mirrors only the horse. The exporter
reflects its pivot and saddle sockets and reorders the mounted frame
records to match the mare. The original Millrace project stays unchanged.
`check` re-exports to a temporary directory and compares bytes. Check
with the same Aseprite version because its version appears in the JSON.
The committed export used a local CLI build from the Aseprite v1.3.18.7
source release, reported as `1.3.18.7-dev`.

## Cost and verification

| Art | File bytes | Decoded RGBA8 bytes |
|---|---:|---:|
| On-foot composite | 19,072 | 397,824 |
| Mounted rider | 23,207 | 397,824 |
| Eight-direction mare | 18,670 | 397,824 |
| Six optional on-foot layers | 31,243 | 2,386,944 |
| Total PNGs | 92,192 | 3,580,416 |

Each grid contains 64 × 42 × 37 pixels at four bytes per texel.
The three JSON files total 80,262 bytes. Editable sources total 137,623 bytes.
The on-foot preview uses one composite. Riding uses the rider and mare.
The layers let the test rebuild the outfit through the
[layer compositor](../../docs/ARCHITECTURE.md#character-composition).
These figures exclude atlas padding, material pages, allocator overhead,
other Millrace assets and the review image. They do not measure GPU residency.

[The pose test](../../tests/render/actor_test.cpp) rebuilds the contact sheet,
compares the layered and baked pixels on every frame, and checks the attack
window opens at tick 12 and closes at tick 18 at 60 Hz. It tests animation
events, not physical hit shapes. [The staging tests](test_actor.py) cover
malformed data, interrupted exports and source isolation. CI can run these
without Aseprite. A fresh export and an independent artist's walkthrough
are separate manual checks.
