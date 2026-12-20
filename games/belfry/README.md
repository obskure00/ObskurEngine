# Ashbell Training

Defeat the Bell Warden with Sedge. The fight starts as soon as you select **New game**. You can retry on either result screen, or open **Pause → Retry fight** during the duel. Training uses its own preference folder. The stock menus omit save and load, and autosave stays off.

## First play on Windows

Start in the repository root on the revision containing this folder. Close any running player before rebuilding. In PowerShell, run each line separately.

```powershell
cmake --preset windows-mingw-dev
cmake --build --preset windows-mingw-dev --target obskur_player
$player = ".\build\windows-mingw-dev\bin\obskur_player.exe"
& $player games/belfry --engine-assets assets --resolution 1280x720
```

Use the arrow keys and Enter to navigate. Before the first attempt, open **Options → Video → Combat feedback**. Turn Reduce motion on, Impact sounds and Vibration off, and lower Hit flash to zero. Leave the main sound and Effects volume audible if possible. Return to the title and choose **New game**.

| Action | Keyboard | Controller |
| --- | --- | --- |
| Move and aim | WASD or arrows | Left stick or D-pad |
| Thrust at close range | J | East button |
| Fire a bolt | R | Right shoulder |
| Dodge in place | K or left Shift | North button |
| Pause | Escape | Start |
| Confirm | Enter | South button |

Attacks follow the last cardinal direction you faced. Tap once per attack. Try the spear and the bolt on separate attempts. If you die, take a moment to recall what happened before retrying.

### What to report

A first-time player should play before seeing the recordings. Please describe what gave each attack away, how you tried to avoid it and what you think caused your first death. Mention any hit that seemed unfair, the control you used and where you were standing. If you won immediately, try one more round without defending to check whether you can explain the loss.

<details>
<summary>After the playtest — fight rules and recordings</summary>

The opening strike locks a ground circle. Step beyond its edge or time a dodge. At half health the guardian changes to a straight projectile. The line marks its aim. Cross that line before release or time a dodge for the passing shot. A dashed warning becomes solid on release. The sound changes from a low repeated pulse to a rising note. A dodge gives a brief invulnerable window without moving Sedge.

The fixtures capture normal inputs from the title through victory. The melee run uses eight thrusts, the ranged run eleven bolts. Both use dodge. For a verification run in the development build, use the same PowerShell session.

```powershell
& $player games/belfry --engine-assets assets --hidden --mute --pref-path build/ashbell-replay --steps 320 --playtest-replay tests/fixtures/playtest/ashbell_spear.json
& $player games/belfry --engine-assets assets --hidden --mute --pref-path build/ashbell-replay --steps 610 --playtest-replay tests/fixtures/playtest/ashbell_light.json
```

Look for six matching hashes for the spear and eleven for the bolt. The automated tests also retry after victory, repeated deaths and a shot in flight. These checks establish repeatability. A first-time player's account is still needed to judge readability and fairness.

</details>

## Art and project notes

The arena uses the project's [courtyard art](../../art/courtyard/README.md) and the [Sedge export](../../art/actors/README.md). The map, placement and combat records belong to this project. The lantern sprite supplies a small cropped light for both projectiles. The Warden holds its ground. The training controller uses four combat directions, and the thrust checks a short area in front of the player. The game supports the stock Lua-enabled player. No art tools are needed to run it.
