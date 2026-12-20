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

Use the arrow keys and Enter to navigate. Open **Options → Video → Combat feedback**. Preferences persist between builds. To hear the new cues, turn **Impact sounds** on and keep Master and Effects audible. A low Hit flash setting is enough. Reduce motion can stay on. Gold marks beside a number mean you landed a hit. A red minus and a lower thud mean you took damage. Return to the title and choose **New game**.

| Action | Keyboard | Controller |
| --- | --- | --- |
| Move and face | WASD or arrows | Left stick or D-pad |
| Thrust at close range | J | East button |
| Fire a bolt | Aim with the mouse and press R | Right shoulder, along facing |
| Dodge forward | K or left Shift | North button |
| Pause | Escape | Start |
| Confirm | Enter | South button |

Tap once per action. Thrust follows your facing. Aim the bolt at torso height. The point locks when you press R, even if you keep moving. A pointer outside the game view falls back to facing.

Tap Dodge to burst in the direction Sedge is looking, even from rest. During an aimed attack he follows the weapon direction, including diagonals. Dodge can interrupt either attack on the same tick. A bolt already in flight continues. Protection starts on the press and ends with the burst. The cooldown is 0.55 seconds from the press. Wait for the cooldown shading to clear before tapping again.

Try the spear and the bolt on separate attempts. If you die, take a moment to recall what happened before retrying.

### What to report

A first-time player should play before seeing the recordings. Please describe what gave each attack away, how you tried to avoid it and what you think caused your first death. Mention any hit that seemed unfair, the control you used and where you were standing. If you won immediately, try one more round without defending to check whether you can explain the loss.

<details>
<summary>After the playtest — fight rules and recordings</summary>

The opening strike locks a ground circle. Step beyond its edge or time a dodge. At half health the guardian changes to a straight projectile. The line marks its aim. Cross that line before release or time a dodge for the passing shot. A dashed warning becomes solid on release. The sound changes from a low repeated pulse to a rising note. A dodge moves and protects for 0.15 seconds from the press (nine ticks at 60 Hz), covering up to 22.5 world units before collisions. Damage from an earlier contact still applies.

The fixtures capture normal inputs from the title through victory. The melee run uses eight thrusts and turns away to evade the opening attack. The ranged run uses eleven mouse-aimed bolts and forward dodges. The development player waits for initial assets before starting replay. For a verification run in the development build, use the same PowerShell session.

```powershell
& $player games/belfry --engine-assets assets --hidden --mute --pref-path build/ashbell-replay --steps 320 --playtest-replay tests/fixtures/playtest/ashbell_spear.json
& $player games/belfry --engine-assets assets --hidden --mute --pref-path build/ashbell-replay --steps 610 --playtest-replay tests/fixtures/playtest/ashbell_light.json
```

Look for six matching hashes for the spear and eleven for the bolt. The automated tests also retry after victory, repeated deaths and a shot in flight. These checks establish repeatability. The first player confirmed the mouse aim and reported that the moving dodge still felt delayed. The current version lets a dodge interrupt an attack immediately and follows the displayed facing. On `6270161`, the player identified the opening strike by the ground circle and the projectile by the line. They dodged out of the way, understood that mistiming a dodge caused a death and reported that the fight felt fair.

</details>

## Art and project notes

The arena uses the project's [courtyard art](../../art/courtyard/README.md) and the [Sedge export](../../art/actors/README.md). The map, placement and combat records belong to this project. The lantern sprite supplies a small cropped light for both projectiles. The Warden holds its ground. The thrust checks a short area in front of the player. Aimed bolts use all eight Sedge attack poses. The forward dodge reuses the run cycle. See the [ability examples](../../docs/ARCHITECTURE.md#action-timing-m221) for changing travel, timing and animation. The game supports the stock Lua-enabled player. No art tools are needed to run it.

## Try a new caster in the editor

Launch the development player as above. Open **F1 → Database**. In the
**Actor trial** tab choose `warden` as the enemy, `party` as the target
faction and a distance of 16. Click **Run trial** at 100% and again at
50% enemy health. Look for the change from `watch` and Toll to `storm`
and Cinder. Both attacks use the arena’s real brain and ability records.

To build a new enemy without changing the shipped encounter, switch to
**Form**. Choose each type in the toolbar, enter the ID in **new id**,
click **New** and set the fields below. Leave other fields at their defaults.
You can try the entire example without saving.

| Type | New ID | Fields to set |
| --- | --- | --- |
| ItemDef | `shard` | `name` = `Shard` |
| LootTableDef | `splinters` | `entries` = `shard w1 x1-3, nothing w1` |
| AbilityDef | `pulse` | `effects` = `area`, `power` = 150, `clip` = `attack` |
| BrainDef | `ringer` | `abilities` = `pulse 1` |
| EnemyDef | `novice` | `brain` = `ringer`, `stats` = `hp 30, attack 10`, `loot` = `splinters` |

Return to **Actor trial**. Choose `novice`, 100% health, distance 16,
seed 42 and 1,000 samples. Leave target class and gear empty. Expect 15
damage per contact, a 50% chance of receiving a shard stack and one shard
per defeat on average. Measured loot fluctuates with the seed. Repeat the
same settings to reproduce it. Use **Ability** to jump to the cast form.
Select Sedge under **Entities** to inspect the attack clip on that sheet.

This trial checks the first cast on a flat map. It leaves the encounter,
player, saves and live random sequence alone. To discard this example,
use **Relationships → Reopen from disk** only if you have no other unsaved
record edits to keep. See [Actor trials](../../docs/ARCHITECTURE.md#179-actor-trials)
for the scope of the predictions.
