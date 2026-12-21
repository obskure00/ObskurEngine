# The Silent Chapel · production trial record

[Windows designer exercise](README.md) · [Campaign](../../../games/chapel/README.md) · [Roadmap](../../../docs/ROADMAP.md#m275-independent-production-trial)

## Windows trial results

The project owner used the Windows MinGW build at [`2a9f10b`](https://github.com/obskure00/ObskurEngine/commit/2a9f10bc192391e86034ac1b0c50f723da73eeb2)
and supplied the [Doom plan](doom.json). The trial used step-by-step
PowerShell and gameplay guidance. The creator chose the nave, stone props,
Gerd in the Scribe costume, the gift Success and a 24 HP Warden. The first
draft used a custom name in the layout field. The creator switched that
field to `nave` with help before generating the projects.

| Check | Creator's report |
| --- | --- |
| Cook validation | Both projects passed with 52 files, zero errors and zero warnings each. |
| Classic | The creator visited Doom, declined and then accepted Success. Gerd remembered the gift on the next visit. The creator reported success after following the peaceful route through credits. |
| Painterly | The creator reported that the Painterly walkthrough worked, including defeating the Warden and reaching *The Broken Oath*. |

### Reproduce Doom

In the [Windows instructions](README.md), replace step 2 with this block
to use the submitted plan without editing it.

```powershell
$work = Join-Path $PWD ("build/doom-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $work | Out-Null
$plan = Join-Path $work "plan.json"
Copy-Item "art/chapel/trial/doom.json" $plan
```

Resume at step 3. Walk up into the blue sign in the nave to enter Doom.
Use E to talk to Gerd and A to return west.
The [original nave](captures/before.png) has a lamp at the same spot.

![Developer replay of Gerd after the first gift](captures/gerd.png)

This capture comes from a separate Linux developer replay of the submitted
plan. Both endings passed in both styles with 1,479 assertions. On Mesa
llvmpipe the second Painterly returns to the nave took 620.1 and 611.3 ms.
Those numbers describe the software renderer only.

## Content inventory for the release candidate

| Scope | Included content |
| --- | --- |
| Base game | [The Silent Chapel](../../../games/chapel) with Orchard, Nave, Crypt and Cloister, Rill's page, Nell's optional ribbon, the Scribe's two promises, the Warden, the return seal, two epilogues and shared credits |
| Presentations | [Classic](../CLASSIC.md) and the [Painterly overlay](../PAINTERLY.md). Both use Sedge, the campaign HUD and the [shared sound cues](../BRIEF.md). |
| Optional exercise | [Room authoring tool](../trial.py), Doom and Flood Garden plans, keeper Ink source and compiled story, one side room with a pair of props, a new actor and unique gift, one encounter edit, comparison frames and validation tests |
| Separate regression fixture | [Hollow Bell](../../../games/sample) stays unchanged. Generated exercise copies stay under the creator's build folder. |

The side room is optional. Walk east from the nave to play the regular route.
The example gives the Warden 24 HP. The original project keeps 32 HP. The
trial adds no new engine system or native module. Existing project art and
the new story follow the [production brief](../BRIEF.md#sources-responsibilities-and-exports).

## Follow the change

1. The [tool](../trial.py) checks the plan and creates two new project
   folders with a separate title. The saved `design.json` reproduces the
   change with the same source revision. Rebuilding creates fresh projects.
   Back up any later hand edits separately.
2. `maps/nave.tmj` gains a warp under a blue sign. `maps/memory.tmj` borrows
   terrain, walls and scenery from the selected map. Old doors, NPCs and the
   cloister completion marker are excluded. The west exit leads to the nave
   start. The sign reuses a bell sprite without the crypt interaction.
3. The keeper borrows a costume with its style-specific pivot. The prefab
   points at `data/npcs/keeper.json` and the `keeper` knot. The template
   inserts display labels in plain text in both [Ink source](keeper.ink)
   and [compiled story](keeper.ink.json). To change story logic, rebuild the
   template using inklecate 1.2.1 and keep the two label tokens in text.
4. Accepting adds the key item from `data/items/memory.json`. Only successful
   delivery sets `chapel.received`. Declining leaves the offer open. The
   keepsake is a souvenir and does not gate the ending. The Warden's stats
   live in `data/enemies/records.json`.

## Reproduce the developer checks

In the example, Maren offers a Brass Finch in the Flood Garden. The same
nave view shows the original lamp and the new blue exit. After leaving the
room and returning, Maren remembers the gift.

| Before | After | In the new room |
| --- | --- | --- |
| ![Lamp](captures/before.png) | ![Entrance](captures/entrance.png) | ![Garden](captures/memory.png) |

![Keeper on a repeat visit](captures/keeper.png)

[Painterly view from the same room](captures/painterly.png)

From the repository root with the Windows development preset configured,
use a fresh PowerShell session. The first two tests check authoring and
the unmodified lamp. The third checks both generated projects with Cook
and plays through both endings. Painterly playback is optional and slower.

```powershell
cmake --build --preset windows-mingw-dev --target obskur_render_tests obskur_cook
python -B art/chapel/test_trial.py
$bin = ".\\build\\windows-mingw-dev\\bin"
& "$bin\\obskur_render_tests.exe" -tc="*Silent Chapel: side room*"
$env:OBSKUR_CHAPEL_TRIAL_PAINTERLY = "1"
try {
    python -B art/chapel/test_trial.py --play "$bin\\obskur_cook.exe" "$bin\\obskur_render_tests.exe"
} finally {
    Remove-Item Env:OBSKUR_CHAPEL_TRIAL_PAINTERLY
}
```

The runner writes PNGs in the temporary directory under
`obskur_render_tests/{chapel-before,trial-classic,trial-paint}`. For a custom
run, set `OBSKUR_CHAPEL_TRIAL` to the absolute folder containing `design.json`
and both projects before running the filtered executable. Clear it after use.
The tests drive the player from New game via the courier, the new room,
refusal, acceptance and a second visit, then the Scribe, crypt, cloister,
Rill and credits. They check the keeper's name, gift text and count, actual
Warden HP and ending. The original lamp test checks that walking north in
the unchanged game stays in the nave.

## Findings and limits

| Category | Evidence and action |
| --- | --- |
| Tool or runtime issue | The Painterly return from the side room sometimes exceeded the 500 ms map budget under Mesa llvmpipe. In an isolated rerun the first returns took 336.6 and 301.0 ms. The second returns took 815.6 and 702.8 ms. Classic ranged from 33.5 to 41.0 ms. Retain this route for the post-M27 review. The warnings did not interrupt travel. |
| Documentation | The layout prompt now explicitly asks for a template and gives Doom as an example of a room name. The two blue bells require different actions. The walkthrough distinguishes walking into the sign from pressing E at the crypt bell. It also explains shared saves, unique output folders and how to recover a rejected plan. |
| Content work | The exercise offers two layouts, three pairs of props and two existing costumes. It constrains display labels and encounter HP. Free placement and bespoke character art require further editing of the generated Tiled maps and assets. |

Developer runs used the Linux GCC editor, a hidden window, software
rendering and dummy audio. The Windows reports above come from the creator.
