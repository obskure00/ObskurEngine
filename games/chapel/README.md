# The Silent Chapel

A short, original quest in the stock player. The [Classic art pass](../../art/chapel/CLASSIC.md) runs at 240×135.
The [Painterly pass](../../art/chapel/PAINTERLY.md) uses 640×360 and a fourfold art grid.
See the [production brief](../../art/chapel/BRIEF.md) for the route, sources
and test captures. No native game module, Tiled or Ink compiler is needed to play.

From the repository root in PowerShell, use a build with scripting enabled.

```powershell
cmake --preset windows-mingw-dev
cmake --build --preset windows-mingw-dev --target obskur_player obskur_cook
$bin = ".\build\windows-mingw-dev\bin"
& "$bin\obskur_cook.exe" validate games/chapel
& "$bin\obskur_player.exe" games/chapel --engine-assets assets --resolution 1920x1080
```

For Painterly, run the following in the same PowerShell session. Python 3.10+
copies the game and its art into a new folder. The unique name keeps earlier
playtests safe. The game uses the same controls in both styles.

```powershell
$paint = Join-Path $PWD ("build/chapel-" + [guid]::NewGuid().ToString("N"))
python -B art/chapel/painterly.py --stage $paint
& "$bin\obskur_cook.exe" validate $paint
& "$bin\obskur_player.exe" $paint --engine-assets assets --resolution 1280x720
```

## Walkthrough

1. Select **New game** with Enter. Press E beside Rill, the mounted courier on
   the left. Use arrows and Enter to accept the page and finish the conversation.
2. Hold D toward the chapel door. Release D on the fade. In the nave stop
   near the blue-robed Scribe in the middle of the lamps and press E. Choose
   a promise. Talking again will remind you of it.
3. Go right to the crypt. **Restore the names** by pressing E near the small
   bell just left of the Warden. For **Challenge the Warden**, face right and
   press J near the Warden or aim the mouse and tap R to shoot. Move with WASD.
   K dodges along your facing. Leave the circle or line before the hit.
4. Go right through the cloister and right again to the orchard. Talk to Rill,
   accept the seal and finish the dialogue. Play a new game for the other ending.

A leads back from the nave or crypt if you missed a conversation. Passing the
Warden and walking the loop early will not complete the quest. Returning to
the orchard through the nave skips the cloister and cannot turn in the page.

To edit the story, change `register.ink`, then run
`inklecate -o games/chapel/register.ink.json games/chapel/register.ink`
from the repository root with inklecate 1.2.1 and commit both files.
Open the four `maps/*.tmj` in Tiled. Keep the named spawns and relative
door destinations paired. Validate again and play both routes after editing.
