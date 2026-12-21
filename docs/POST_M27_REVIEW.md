# Engineering review after M27

**In progress.** The baseline is [45079ae](https://github.com/obskure00/ObskurEngine/commit/45079ae20bf0f598132bd613ac1b7b7aff6a774f),
the merge of [the independent Chapel trial](../art/chapel/trial/RECORD.md).
This is a new pass over the whole repository, including the systems covered
by the [M21 review](POST_M21_REVIEW.md). The inventory is complete.
Behavioural review, fixes and verification continue below. M28 is outside scope.

## Coverage

Counts come from the tracked tree at the baseline. Each file belongs to
one row. Paths in the first two rows are relative to [engine/src](../engine/src).
Each row lists the areas to inspect beyond file and build checks.

| Area | Files | Review focus |
|---|---:|---|
| core 27, sim 99, rpg 68, script 7 | 201 | Ownership, fixed steps, physics, data decoding, world state, combat, saves, optional modules, script bindings |
| app 51, audio 9, editor 41, gfx 25, platform 4, render 41, ui 18 | 189 | Engine lifetime, map changes, audio, forms, GPU state, batching, input, HUD and accessibility |
| Other engine files | 3 | Targets and build boundaries |
| apps 36, tools 16, templates 19 | 71 | Demos, player, native example, import, validation, measurements, new project |
| art 125, assets 102, games 264 | 491 | Source art, generators, runtime data, story and project consistency |
| tests | 523 | Fixtures, assertions, regressions, platform coverage and test isolation |
| Root 7, cmake 6, .github 1, third_party 8 | 22 | Build variants, dependency provenance, vendored code and automation |
| docs | 9 | Contracts, navigation, commands and illustrations |
| **Total** | **1,509** | |

### Baseline evidence

* Enumerated with `git ls-tree -r --name-only 45079ae`. Decoded 380 PNGs,
  checked frame lengths in 11 WAVs, probed four MP4 streams with ffprobe and
  checked three Aseprite signatures. A signature check alone cannot establish
  layer correctness or artistic quality.
* Parsed 268 JSON files, 49 TSJs, 29 TMJs and two Tiled project files
  with duplicate-key rejection. Checked two CSVs for consistent field
  counts. Parsed 30 Python sources with `ast.parse`, loaded 24 Lua sources
  through Lua's compiler and ran `node --check` on the JavaScript source.
  Recompiling all nine Ink stories with inklecate reproduced their checked-in
  bytes. Other text decoded as UTF-8 with optional BOM.
* Resolved 425 relative Markdown file references in 20 documents. A second
  pass including this report matched 99 local Markdown fragments against
  generated heading identifiers. External links and the actual commands
  require separate checks.
* Grouped direct quoted includes resolving under `engine/src` by module.
  The resulting graph admits a topological ordering. Core has no outgoing
  module edge, sim depends on core and app joins the higher layers. This
  test cannot detect runtime cycles through callbacks or untracked includes.
  The largest change surfaces include [scene.hpp](../engine/src/sim/scene/scene.hpp)
  (139 direct includes), [components.hpp](../engine/src/sim/scene/components.hpp)
  (82) and [engine.hpp](../engine/src/app/engine.hpp) (51).
  Inspect ownership and policy boundaries before splitting these interfaces.
* Compared each configured checkout's HEAD with the resolved tag or commit
  in [Dependencies.cmake](../cmake/Dependencies.cmake). All 12 matched.
  The latest-release labels on GitHub alone are poor upgrade criteria.
  Lua 5.5 changes the 5.4 compatibility target, ImGui uses the docking line,
  inkcpp has UE-specific patches, stb uses a commit and sol2's release label
  predates the pinned tag. Review integration tests before changing any of them.
  `python3 -B tests/ci_workflows.py` passed for both workflows.

## Findings and order of work

High priority covers data loss, incorrect persistent state and resource
growth during ordinary play. Medium covers narrower correctness problems
and build reliability. Low covers maintainability and documentation drift.
Each fix needs a focused regression and a check of adjacent behaviour.

| ID | Priority | Evidence and plan |
|---|---|---|
| R1 | High | Repeated travel reserves new atlas space indefinitely. Recycle retired regions and check both Chapel styles. See below. |
| R2 | High | [Engine::travel](../engine/src/app/engine_travel.cpp) loads the destination, ignores a failed `placeParty` and can autosave. Exercise absent markers and check the map, party and save before changing the load boundary. |
| R3 | High | [writeCampaign](../engine/src/rpg/save/campaign.cpp) guards the primary against overwriting a future version or another profile. In temporary directories, populating either backup position with a future save or another profile let the next rotation replace it in all four cases. Check every destination before the first write and verify byte preservation. |
| R4 | Medium | [GameFlow::begin](../engine/src/app/game_flow.cpp) chooses the newest readable envelope. Test Continue with an incompatible but readable slot and a playable older slot. |
| R5 | Medium | The [main workflow](../.github/workflows/ci.yml) and [template](../templates/project/.github/workflows/ci.yml) depend on actions declaring Node 20. Check Node 24 replacements, permissions, runner support and artifact handling. Track actions with no compatible update separately. |

### R1 · Atlas ownership during travel

[Engine::loadMap](../engine/src/app/engine_map.cpp) cleared its tile table
without returning the allocations. The same loss occurred on sprite release
and removal of [split frames](../engine/src/render/atlas.cpp). Texture
counts can remain flat until a page fills, masking the increasing demand.

The [travel test](../tests/render/travel_test.cpp) grew from 52 to 156
reserved regions over four more round trips. Running the [side room
test](../tests/render/chapel_test.cpp) with the [Doom plan](../art/chapel/trial/doom.json)
on Linux with Mesa software rendering gave the following results on
both story routes. Measurements bracket one repeat visit from the nave.

| Style | Regions before fix | Layers before fix | Regions after fix | Layers after fix |
|---|---|---|---|---|
| Classic | 295 → 442 | 1 → 1 | 82 → 82 | 1 → 1 |
| Painterly | 299 → 447 | 2 → 4 | 84 → 84 | 2 → 2 peaceful, 1 → 1 combat |

The invariant is stable capacity within a run. Packing order can change
the initial number of layers. All 13 focused render tests passed (15,350
assertions). To reproduce from the repository root with a fresh output
path and a development build, run the following in a POSIX shell.

```sh
out="$(mktemp -d)/doom"
python3 -B art/chapel/trial.py art/chapel/trial/doom.json --out "$out"
(
  cd build/linux-gcc-dev || exit 1
  OBSKUR_CHAPEL_TRIAL="$out" OBSKUR_CHAPEL_TRIAL_PAINTERLY=1 \
    bin/obskur_render_tests -tc='*atlas*,*texture memory stabilises*,*Silent Chapel: side room*,*Prepared travel*'
)
```

An owner now returns an obsolete slot once. A matching image can reuse its
full capacity while all other live regions retain their coordinates.
[Atlas tests](../tests/render/atlas_test.cpp) check picking, colour, lighting,
padding, shrunk images, removed frames and concurrent live slots.
[Limits](ATLAS_LIMITS.md) include fragmentation across sizes, bulk uploads
and retained GPU layers. These software tests measure allocation behaviour.
Some travel calls still exceeded 500 ms on llvmpipe under concurrent
test and analysis load. Hardware frame times remain unmeasured here.

Local verification used GCC 14 with editor and scripting enabled. All
1,007 CTest entries passed. Running the test binaries separately also
passed all 674 unit cases and 296 render cases in their respective
processes, including golden comparisons. These runs overlap in coverage.
