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

Both styles share a title, preferences and save slots. Pick an empty manual
slot for each route. Crossing a door replaces the autosave. To try the access
settings, open **Options → Video**. **Interface size** includes High contrast,
Number ability slots and NPC subtitles. **Combat feedback** includes Reduce
motion. Return with Back. Preferences persist independently of the story.

1. Select **New game** with Enter. Press E beside Rill, the mounted courier on
   the left. Use arrows and Enter to accept the page and five gold. Declining
   first is safe. Rill offers the page again.
2. Hold D toward the chapel door. Release D on the fade. At the entrance to
   the nave, press E beside Nell, the merchant with the striped basket. From
   Buy, press Down to Trade, then Enter to buy the only burial ribbon for
   five gold. Escape closes the shop. You can skip the purchase on either route.
3. Walk right to the blue-robed Scribe in the middle of the lamps and press
   E. Choose a promise and finish talking. The decision sticks. To test it,
   press Escape, choose **Save** and select a free slot. Close and reopen the
   player. Choose **Load** at the title and select that slot. Talk to the
   Scribe again to hear your promise.
4. Go right to the crypt. Follow the route you chose.

   | Promise | In the crypt | Rill's epilogue |
   | --- | --- | --- |
   | Restore the names | Press E near the little blue bell just left of the Warden. It steps aside alive. | The Names Restored |
   | Challenge the Warden | Face right and press J near the Warden or aim the mouse and tap R to shoot. Move with WASD. K dodges along your facing. Leave the circle or line before the hit. | The Broken Oath |

   To test recovery during the challenge, stand near the Warden until Sedge
   falls. Select **Continue**. It loads the newest valid save, normally the
   crypt entrance autosave. The promise and purchase should survive.
5. Go right through the cloister and right again to the orchard. Talk to
   Rill and choose **Accept the seal**. If you brought the ribbon, Rill takes
   it for the bell rope. Check the epilogue above. **Finish the journey**
   completes the quest, awards one seal and opens the shared *The Silent
   Chapel / ObskurEngine* credits. Start a new game for the other ending.

A leads back from the nave or crypt if you missed a conversation. Passing the
Warden and walking the loop early will not complete the quest. Returning to
the orchard through the nave skips the cloister and cannot turn in the page.

To edit the story, change `register.ink`, then run
`inklecate -o games/chapel/register.ink.json games/chapel/register.ink`
from the repository root with inklecate 1.2.1 and commit both files.
Open the four `maps/*.tmj` in Tiled. Keep the named spawns and relative
door destinations paired. Validate again and play both routes after editing.

## Design a side room

Follow the [independent trial](../../art/chapel/trial/README.md) to give
the nave a new door, add a keeper with a unique gift and tune the Warden
fight. The exercise creates two separate, editable game folders.

## Campaign checks

[The player tests](../../tests/render/chapel_test.cpp) use temporary profiles.
Uninterrupted runs in both styles skip the shop and compare the world and
combat frames. The Classic restart runs buy the ribbon, repeat the trade,
save and load both promises through the menus, then die and Continue on the
challenge route. They set accessibility preferences through the settings
API and check persistence after restarting. A separate run tries trading
without money. Cook tests also remove artwork and break a stock reference.

For a second pair of restart runs in Painterly, use the optional switch below.
Leave golden updates off. The denser frames can be slow on software rendering.

```powershell
cmake --build --preset windows-mingw-dev --target obskur_render_tests
$env:OBSKUR_CHAPEL_RESTART_PAINTERLY = "1"
try {
    & "$bin\obskur_render_tests.exe" -tc="*Silent Chapel*"
} finally {
    Remove-Item Env:OBSKUR_CHAPEL_RESTART_PAINTERLY
}
```
