# Design a side room for The Silent Chapel

Use the room tool to add your own location, a keeper, a one-time gift and a
change to the Warden fight. Play your edited game in both styles. The tool
makes copies under `build`. It needs Python 3.10+ and the scripting-enabled
stock player. You can use the M27.4 player. No source edits, Tiled, Pillow
or Ink installation are needed.

## 1. Prepare on Windows

Open PowerShell at the repository root. Check your worktree first.

```powershell
git status --short --branch
```

If there are changed files below the branch line, keep those edits safe
before switching. With a clean tree, these commands check out the trial
and build the two programs. A detached HEAD is fine.

```powershell
git fetch origin
git switch --detach origin/codex/m27-5-independent-trial
git rev-parse --short HEAD
cmake --preset windows-mingw-dev
cmake --build --preset windows-mingw-dev --target obskur_cook obskur_player
$bin = ".\\build\\windows-mingw-dev\\bin"
```

After the trial is merged you can use an up-to-date `main` instead. Keep
the same PowerShell session for the remaining steps.

## 2. Author your design

Pick your own names for the room, keeper and reward. Use 1–18 English letters
and internal spaces for each. For the other prompts enter one of the exact
values shown. For example, [Doom](doom.json) is the room name and `nave`
is its layout. The layout prompt selects a map template. It accepts only
`cloister` or `nave`. The original fight has 32 HP. Change it to 20, 24 or 28.

| Choice | What it changes |
| --- | --- |
| `cloister` or `nave` | Open garden or vaulted interior, each with a west exit |
| `Heather`, `Lantern` or `Stone` | Pair of props beside the keeper |
| `Scribe` or `Merchant` | Costume borrowed by your new character |
| Warden HP | Starting health in the crypt. The second phase still begins at half health. |

```powershell
$work = Join-Path $PWD ("build/trial-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $work | Out-Null
$plan = Join-Path $work "plan.json"
[ordered]@{
    room = (Read-Host "Room name")
    layout = (Read-Host "Layout template (type cloister or nave)")
    decoration = (Read-Host "Heather, Lantern or Stone")
    keeper = (Read-Host "Keeper name")
    costume = (Read-Host "Scribe or Merchant")
    gift = (Read-Host "Gift name")
    wardenHp = [int](Read-Host "20, 24 or 28")
} | ConvertTo-Json | Set-Content -Encoding UTF8 $plan
Get-Content $plan
```

## 3. Create and validate the projects

```powershell
$out = Join-Path $work ("games-" + [guid]::NewGuid().ToString("N"))
python -B art/chapel/trial.py $plan --out $out
if ($LASTEXITCODE -ne 0) { throw "Check the plan values above" }
foreach ($style in "Classic","Painterly") {
    & "$bin\\obskur_cook.exe" validate "$out\\$style"
    if ($LASTEXITCODE -ne 0) { throw "Check the $style validation log" }
}
```

Expect zero errors and warnings for each project. If a name or choice was
rejected, edit the plan with `notepad $plan`, save it and repeat step 3.
Each run uses a fresh destination. Both styles share preferences and saves
under the title `Chapel Trial` followed by your room name. Pick **New game**
each time. Reusing a room name reuses its autosave location.

## 4. Play Classic

```powershell
& "$bin\\obskur_player.exe" "$out\\Classic" --engine-assets assets --resolution 1920x1080
```

1. From **New game**, press E beside Rill and accept the page. Use Enter
   to advance and the arrow keys for choices. Walk right with D. Release
   the key when the scene fades.
2. At the nave entrance, **hold W straight up toward the small blue bell**
   above Sedge. Release W on the fade. Walking into it opens your side
   room. If you passed it, return to the spot just right of the merchant.
3. Press E on arrival. Check the keeper's name and the room name. Decline
   the gift once, talk again and accept it. Finish the conversation. Leave
   to the left with A, then re-enter with W. The keeper should remember
   your gift and offer no second copy. Leave again with A.
4. Move right to the blue Scribe, press E, choose **Restore the names**
   and go right to the crypt. Here the blue bell needs E. Pass the
   Warden, go right through the cloister and right again into the orchard.
   Talk to Rill, accept the seal, read **The Names Restored** and choose
   **Finish the journey**. Check that credits appear, then close the game.

| Original nave | New exit | Example side room |
| --- | --- | --- |
| ![Lamp](captures/before.png) | ![Blue sign](captures/entrance.png) | ![Maren in the garden](captures/memory.png) |

## 5. Play Painterly

```powershell
& "$bin\\obskur_player.exe" "$out\\Painterly" --engine-assets assets --resolution 1280x720
```

Repeat the route from **New game**. Visit your room and collect your gift.
This time choose **Challenge the Warden**. In the crypt move close, face
right and use J to strike, or aim the mouse and press R to fire. K dodges.
Avoid the circle and line. Continue after a defeat if needed. Take the
same return path and check **The Broken Oath** and the credits.

![Example Painterly garden](captures/painterly.png)

## 6. Report what happened

Paste the output below into the chat with the two endings you reached, what
happened when you asked for a second gift, and anything that required help.
If something failed, send the step and message instead. No saves, binaries
or hardware reports are needed.

```powershell
git rev-parse --short HEAD
Get-Content "$out\\design.json"
```

[Campaign controls](../../../games/chapel/README.md#walkthrough) ·
[How it works, checks and limitations](RECORD.md)
