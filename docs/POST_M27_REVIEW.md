# Engineering review after M27

**Review complete through [R11](#r11--temporary-files-in-content-tools).** The baseline is [45079ae](https://github.com/obskure00/ObskurEngine/commit/45079ae20bf0f598132bd613ac1b7b7aff6a774f),
the merge of [the independent Chapel trial](../art/chapel/trial/RECORD.md).
This is a new pass over the whole repository, including the systems covered
by the [M21 review](POST_M21_REVIEW.md). The evidence below covers ten fixes and a documentation correction. M28 is outside scope.

[Coverage](#coverage) · [Fix order](#findings-and-order-of-work) ·
[System boundaries](#how-the-systems-fit-together) ·
[Maintainability](#maintainability-and-remaining-risks) ·
[Limits](#limits-of-this-review)

## Coverage

Counts come from the tracked tree at the baseline. Each file belongs to
one row. Paths in the first two rows are relative to [engine/src](../engine/src).
Each row lists the focus of the review beyond file and build checks.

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

### Static analysis and initial triage

Ran clang-tidy 19 against the GCC development compilation database on
all 416 first-party C++ sources (195 engine, 195 tests, 18 apps, eight
tools). The remaining C++ file is the vendored ImGui OpenGL integration.
This was a rolling pass beginning at the M27.5 merge. Rechecked changed
translation units after R1 and R2. The check selection was
`-*,bugprone-*,-bugprone-easily-swappable-parameters,-bugprone-narrowing-conversions,-bugprone-exception-escape,performance-*,misc-redundant-expression,cppcoreguidelines-slicing,readability-misleading-indentation`
with first-party headers included.

After deduplicating identical warning lines, 1,177 remained (1,007 in
tests, 149 in the engine, 16 in apps and five in tools). 998 concern
optional access. The count includes paths that a local analysis cannot
prove safe, such as a prior doctest assertion. Selected reviews follow.

* [RecordDb::insertAfter](../engine/src/sim/data/record_db.cpp) moves
  fields only for the matching key. Object keys are unique. The other
  move warning checks that a [moved-from handle](../tests/unit/sim/assets/asset_manager_test.cpp)
  reports invalid as designed.
* [Diagonal navigation](../engine/src/rpg/ai/nav_grid.cpp) needs signed
  promotion to retain the negative sentinel for missing floor links.
  [Ink compilation](../engine/src/rpg/dialogue/ink.cpp) passes an explicit
  byte count for binary data. World-state IDs, palette colours, map style
  fields and the cook material command pass end pointers to `from_chars`.
* [Actor trials](../engine/src/editor/actor_trial.cpp) explicitly request
  combat. [ProjectRuntime](../engine/src/rpg/project_runtime.cpp) requires
  damage rules before returning that runtime. [Map storage](../engine/src/editor/map_storage.cpp)
  checks editability before serializing. [HUD edits](../engine/src/editor/hud_session.cpp)
  reject replacements that cannot serialize. These invariants matter when
  adding alternative constructors and import paths.

The sweep covers the enabled build configuration. Warning triage is
selective. Platform backends, vendor implementations and disabled paths
need other evidence. Each warning requires its own context.

## Findings and order of work

High priority covers data loss, incorrect persistent state and resource
growth during ordinary play. Medium covers narrower correctness problems
and build reliability. Low covers maintainability and documentation drift.
Each fix needs a focused regression and a check of adjacent behaviour.

| ID | Priority | Evidence and plan |
|---|---|---|
| R1 | High | Repeated travel reserves new atlas space indefinitely. Recycle retired regions and check both Chapel styles. See below. |
| R2 | High | [Engine::travel](../engine/src/app/engine_travel.cpp) loads the destination, ignores a failed `placeParty` and can autosave. Check the destination before replacing the running map. See R2 below. |
| R3 | High | [writeCampaign](../engine/src/rpg/save/campaign.cpp) guards the primary against overwriting a future version or another profile. In temporary directories, populating either backup position with a future save or another profile let the next rotation replace it in all four cases. Check every destination before the first write and verify byte preservation. |
| R4 | Medium | [GameFlow::begin](../engine/src/app/game_flow.cpp) chooses the newest readable envelope. Test Continue with an incompatible but readable slot and a playable older slot. |
| R5 | Medium | The [main workflow](../.github/workflows/ci.yml) and [template](../templates/project/.github/workflows/ci.yml) depend on actions declaring Node 20. Check Node 24 replacements, permissions, runner support and artifact handling. Track actions with no compatible update separately. |
| R6 | Medium | [Loop](../engine/src/core/loop.cpp) accepts positive infinity for time scale and does not check the step duration. Check that bad native configuration cannot stall a tick and preserve valid custom timing. |
| R7 | Medium | A full [SPSC queue](../engine/src/core/spsc_queue.hpp) consumes a rejected move-only item. The [audio overflow warning](../engine/src/audio/audio_engine.cpp) also has an unsynchronized flag. Verify retry, diagnostic throttling and concurrent draining. |
| R8 | Medium | The [playtest reader](../engine/src/app/playtest.cpp) can report unreachable checkpoints as matched. Require complete coverage and a successful comparison before the [player](../engine/src/app/entry.cpp) exits successfully. |
| R9 | Medium | [Prefab validation](../tools/cook/validate_project.cpp) can pass references that fail in play. Use the runtime's path rules and supported sound extensions, then validate every game. |
| R10 | Low | [README](../README.md) and [architecture](ARCHITECTURE.md) describe outdated commands, paths and integration points. Match them to the current targets and examples. |
| R11 | High | [Aseprite](../tools/cook/aseprite_cook.cpp) can overwrite project notes and [Ink](../tools/cook/ink_cook.cpp) checks share outputs. Isolate temporary files and verify relative paths. |

### R1 · Atlas ownership during travel

[PR #199](https://github.com/obskure00/ObskurEngine/pull/199) passed all 11
checks and merged at `f234cdb`. Its tree matches the tested head.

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

### R2 · Validate the arrival point before travel

[PR #200](https://github.com/obskure00/ObskurEngine/pull/200) passed all 11
checks and merged at `02d8ff2`. Its tree matches the tested head.

The [new regression](../tests/render/travel_test.cpp) reproduced 19 failed
assertions at `f234cdb`. A named destination with no matching marker and
a default destination without any markers both replaced the yard, removed
its chest and rotated the autosave. The fade path also committed at midpoint.

[Immediate and faded travel](../engine/src/app/engine_travel.cpp) now retain
the decoded map through activation, sharing the [spawn rule](../engine/src/app/travel_spawn.hpp)
with [prepared travel](../engine/src/app/prepared_travel.cpp). A failed
immediate trip leaves an existing prepared request ready. Starting a fade
still cancels preparation, and the fade reports failure in the log.
Direct map loads for scenery and editor previews need no spawn.

Ten targeted render tests passed (1,153 assertions). The tests compare the
prior autosave byte for byte, check that no backup appeared and verify a
subsequent valid trip and backup. They also cover missing maps, party travel,
mounts, preparation, recovery and allocation stability. These checks cover
marker selection. A marker inside a wall still needs a level design fix.

The full development run passed 1,008 CTest entries. After simplifying
one assertion to compare the optional spawn directly, the same ten
focused cases passed again.

### R3 · Preserve protected backups

[PR #201](https://github.com/obskure00/ObskurEngine/pull/201) passed all 11
checks and merged at `24391bb`. Its tree matches the tested head.

The old [rotation](../engine/src/rpg/save/campaign.cpp) checked a primary
file's profile and version but could replace a protected backup. With a
readable primary, a future save or another profile at either backup
position was overwritten in all four experiments. The corresponding
[regression](../tests/unit/rpg/campaign_test.cpp) failed 14 assertions on
`02d8ff2`. All files in the experiments were temporary.

Rotation now reads each affected generation before writing. It refuses
foreign profiles, future versions and non-file destinations. Unlabelled
legacy saves belong to the default profile. A gap or damage ends the
chain so the next valid backup survives. The last two readable originals
are kept as bytes until the checks succeed, then written oldest first.
A standalone repeat preserved all four protected files. The focused run
passed 20 campaign and save cases (844 assertions), including byte checks
of the primary and both backups, legacy profiles, a corrupt first backup
and a directory occupying a backup path.

Each replacement remains individually atomic. Power loss or an I/O failure
between replacements may leave duplicate generations. There is no
cross-process lock, and two games should not write the same slot concurrently.

The GCC development run passed all 1,010 CTest entries.

### R4 · Recover from an incompatible Continue slot

[PR #202](https://github.com/obskure00/ObskurEngine/pull/202) passed all 11
checks and merged at `5260ef2`. Its tree matches the tested head.

[GameFlow](../engine/src/app/game_flow.cpp) previously tried only the slot
with the newest readable envelope. When that slot referenced a missing
map, Continue silently left the player at Game Over. A regression using
the stock [Hollow Bell project](../games/sample) failed four assertions
on `24391bb` even with two compatible manual saves.

Continue now orders readable slots in the active profile by file time.
Each attempt uses the regular load path, including backup recovery. The
first success closes Game Over. If none loads, the existing localized
error appears and the Title button remains available. The [screen tests](../tests/render/slice_test.cpp)
cover the next playable save, timestamp ties, a same-slot backup, profile
isolation, unchanged file contents and failure feedback. File copies may
change modification times, and a slot's backup can predate another slot.
Use explicit Load for a particular playthrough.

Five focused render cases passed (1,463 assertions), including the Hollow
Bell and Chapel death routes. All 1,011 development CTest entries passed.

### R5 · Workflow action compatibility

[PR #203](https://github.com/obskure00/ObskurEngine/pull/203) passed all 11
checks and merged at `5e5941e`. Its tree matches the tested head.

The original checkout and artifact actions declared Node 20. The hosted
runners already substituted Node 24. Verified the full release commits
and action metadata for [checkout v7.0.1](https://github.com/actions/checkout/tree/3d3c42e5aac5ba805825da76410c181273ba90b1)
and [upload-artifact v7.0.2](https://github.com/actions/upload-artifact/tree/cf430e030ddbb5b0abf93d22962f4752f3646cd9).
Both declare Node 24. The engine and new-project workflows keep identical
checkout pins, read-only permissions and no stored credentials. The two
failure-only uploads remain scoped to render output with hidden files
excluded and archiving enabled.

* Both [workflow tests](../tests/ci_workflows.py) passed under
  `/usr/bin/python3 -I tests/ci_workflows.py`. Nine separate temporary
  edits were rejected, covering credential persistence, checkout opt-in,
  privileged triggers, unconditional uploads, hidden files, archiving,
  upload scope, mismatched pins and write permissions.
* Compared parsed workflows against `5260ef2` after accounting for the new
  revisions and explicit defaults. All remaining fields matched. Running
  the matrix selection script for PR, manual and scheduled events returned
  all seven entries, with five on push as before.
* Generated a temporary game with `obskur_cook new`, compared the copied
  workflow byte for byte, validated all ten files with zero diagnostics
  and ran 300 steps with the local development player. Existing game
  repositories keep their own workflows.
* The MSYS2 setup pin already declares Node 24. The latest tagged
  `ilammy/msvc-dev-cmd` release remains v1.13.0 with a Node 20 declaration.
  Retain its tested pin and monitor runner compatibility until an upstream
  replacement is available. The project template's external CI run and
  upload service on an actual render failure were not exercised locally.

### R6 · Simulation clock bounds

[PR #204](https://github.com/obskure00/ObskurEngine/pull/204) passed all 11
checks and merged at `cca1014`. Its tree matches the tested head.

A native caller could configure a fixed step of zero or less, so the
[loop](../engine/src/core/loop.hpp) never drained its accumulator.
Infinite speed could also leave the accumulator infinite. The
[manual clock](../engine/src/core/clock.cpp) rounded through a signed
integer and could wrap near the end of its unsigned range. All three
new [regressions](../tests/unit/core/loop_test.cpp) failed at `5e5941e`.
They assert the duration before ticking and abort on an unexpected
callback so even the old build finishes the test.

The [constructor](../engine/src/core/loop.cpp) replaces invalid step
or clamp values independently. Nonfinite speed pauses, and an
unrepresentable tick cannot poison a valid partial step. Zero clamp and
valid custom timing remain available. Manual advances cover the full
unsigned range without wrapping. All 16 clock and loop tests passed
(2,382 assertions), including recovery after a rejected frame and an
advance above the signed 64-bit range. The counter guard protects
representation. Games still need sensible time scales for their CPU budget.

All 1,014 CTest entries passed after rebuilding the development targets.

### R7 · Audio queue ownership

[PR #205](https://github.com/obskure00/ObskurEngine/pull/205) passed all 11
checks and merged at `878a3a6`. Its tree matches the tested head.

At `cca1014`, pushing a second unique pointer into a full one-item
queue returned false and destroyed the item. The [retry test](../tests/unit/core/spsc_queue_test.cpp)
failed on that build. Moving after the capacity check preserves the
original pointer through rejection, retry and receipt. Lvalues still copy.
[AudioEngine::send](../engine/src/audio/audio_engine.hpp) keeps its
by-value, drop-on-overflow policy.

On a failed push the producer could access the plain `warnedFull` flag
while the owner reset it in `pump`. A failed push publishes no new
queue entry that would order these accesses. The flag now uses relaxed
atomic operations because it only throttles diagnostics. The release and
acquire operations on queue indices still publish the commands.

All 13 focused cases passed (1,130 assertions), including [two saturation
cycles, a concurrent retry and 20,000 producer attempts](../tests/unit/audio/audio_test.cpp).
A separate GCC ThreadSanitizer run instrumented the audio engine and audio
test translation units. Neither build produced a report. The flag finding
comes from the threading contract and source inspection. These tests use
a headless mixer and make no device latency or sound quality claim.

All 1,018 development CTest entries passed, including 310 render cases.

### R8 · Replay verification

[PR #206](https://github.com/obskure00/ObskurEngine/pull/206) passed all 11
checks and merged at `5f234be`. Its tree matches the tested head.

The [Hollow Bell recording](../tests/fixtures/playtest/hollow_bell.json)
has 880 ticks. At `878a3a6` the player returned success at tick 879.
Removing the last hash or adding one for tick 881 produced claims of
14 or 16 matches respectively. A real-time run with a bad first tick
logged divergence and exited successfully at the frame limit. Both
[reader](../tests/render/slice_test.cpp) and [process](../tests/playtest_cli.py)
regressions failed before the change.

The reader now checks the shape, types, range, uniqueness and coverage
of checkpoint pairs before switching to playback. This also covers a
recording shorter than a second. The editor tracks idle, running, failed
and matched separately. Divergence stops verification at the first
difference. The CLI requires a match on exit for an explicitly requested
replay. An ordinary interactive session remains free to continue.
The [walkthrough](DESIGNER_WALKTHROUGH.md#debugging-and-playtest-reports)
explains which duration to use and how to read the result.

All 1,019 Linux GCC dev CTest entries passed, including 311 render
cases. Both previously failing tests also passed on a focused rerun.
In eight separate process checks only the original complete recording
returned zero. Closing the window manually was not exercised. These
checks establish agreement at recorded checkpoints. A replay still
depends on compatible content, input bindings and starting state.

### R9 · Prefab references

[PR #207](https://github.com/obskure00/ObskurEngine/pull/207) passed all 11
checks and merged at `5122d92`. Its tree matches the tested head.

At `5f234be` a fresh project passed `obskur_cook validate` even with
a missing FLAC or uppercase WAV sound. The validator also accepted
`Sprite.image = sprites/player.png` when only the root held the image,
and `Script.path = ../scripts/player.lua` because the file existed
relative to the prefab. In the actual player [asset conversion](../engine/src/sim/scene/prefab.cpp)
starts at the prefab and the [script host](../engine/src/script/script_host.cpp)
reads the path directly through the VFS. Both [new regression cases](../tests/unit/tools/validate_project_test.cpp)
failed on that build, including six failed assertions.

The validator now uses reflected asset fields and the script path to
choose the correct base. It shares [sound extension recognition](../engine/src/sim/assets/sound.cpp)
with playback. The error names the search location. A third test covers
custom text fields, which still permit both locations for file-like values.
Native validators need to register their component metadata first.

The focused run passed 36 cases and 2,093 assertions. The four broken
projects now return failure and the two valid controls pass. All six
games, the starter and the two test projects passed with zero errors and
warnings. File existence alone cannot establish codec support, correct
media contents or the semantics of unknown game-defined fields.

All 1,022 Linux GCC development CTest entries passed, including 311 render cases.

### R10 · Documentation drift

The [root introduction](../README.md) promised one executable for each
milestone. [The build](../CMakeLists.txt) defines standalone demos only
for M1–M13. The old quality list omitted `soft`. In the architecture
document, §6.3 conflated CPU rendering with GL and omitted the headless
authoring target. §16 reversed the asset mount order, listed unavailable
commands and overstated the starter content. §20 used an example module
entry point the build never calls. §21 pointed to absent directories.
These mistakes can send a game developer to the wrong file or API.

Updated the [architecture reference](ARCHITECTURE.md) and README using
the actual targets, stock player, sandbox, native example and starter.
Distinguished current commands from future work and linked the examples
to their implementations. The older design goals remain useful context.
For an exact call signature, read the header for the revision you build.

Checked the table against all 30 module directories, the demo list
against all 13 targets, the project index against six manifests, and the
seven cook verbs against the executable's usage output. The C++ example
matches the compiled sandbox source byte for byte. Ran the sandbox,
all 13 demos, the native player and the stock player with Classic Chapel
at 1280×720 for three hidden fixed steps each in Linux GCC dev. All 16
processes succeeded. Those are startup checks. Gameplay evidence comes
from the tests and trial records above. The Windows instructions were
checked against the preset definitions and executable names.

[PR #208](https://github.com/obskure00/ObskurEngine/pull/208) merged as
`f18e48a` after all ten started checks passed. The
[macOS development job](https://github.com/obskure00/ObskurEngine/actions/runs/50962795235/job/157329125668)
was cancelled for capacity after 15 minutes and two seconds with no runner
and zero steps. The macOS release check passed.

### R11 · Temporary files in content tools

While verifying the guide, I ran two independent checks of different
`story.ink` files with matching committed outputs. Both wrote the same
temporary JSON. Waiting for both writes before reading either made one
check incorrectly fail. Aseprite also cleared a directory derived from
the source stem. During an ordinary export the layer listing could replace
a project's own `hero.layers.txt`. A relative source path failed because
the tool changed directories and then used that same relative folder
again when redirecting the layer list.

[Ink](../tools/cook/ink_cook.cpp) checks and [Aseprite](../tools/cook/aseprite_cook.cpp)
exports now acquire [separate scratch directories](../tools/cook/scratch_directory.hpp)
by atomic creation. Only the owner removes the directory on normal scope
exit, including error returns. Explicit relative tool paths resolve before
the working directory changes. Aseprite still needs a writable temporary
directory even during a normal export. Unreadable layer listings fail
the export.

The [portable ownership test](../tests/unit/tools/cook_ink_test.cpp) checks
overlapping lifetimes. A [Unix CLI test](../tests/cook_checks.py) forces
both Ink writes to overlap, checks cleanup, exercises export and comparison
with relative paths and preserves a pre-existing notes file. It also
covers broken tools, missing temporary storage, a discarded layer list
and stale outputs. Both processes now succeed. The selected clang-tidy
checks on the three changed translation units reported only the existing
logging enum size suggestion. All 1,024 Linux GCC development tests
passed, including 311 render tests on Mesa llvmpipe.

On Linux a real Aseprite 1.3.18.7-dev export and recheck with relative paths
passed and left the notes intact. Ink and actor export checks also passed.
A deliberate comparison against the hero fixture produced by
[make_hero.py](../tests/fixtures/aseprite/make_hero.py) detected byte
differences. All three decoded 288×24 RGBA images matched. Use the
same exporter for byte comparisons. These checks cover separate CLI
processes. Changing the current directory remains process-wide. Serialize
in-process Aseprite calls and exports to the same destination. A forcibly
terminated process may leave temporary files behind.

## How the systems fit together

This second pass included older systems even where a newer feature
appeared to be the source of a symptom. For example, re-entering the
Chapel side room exposed R1 in map and atlas ownership. R7 came from
checking the original producer and consumer contract. The table records
selected review paths beyond the file inventory above.

| Area | Evidence reviewed | Boundary to keep |
|---|---|---|
| Core, platform and input | [Loop](../engine/src/core/loop.cpp), [events](../engine/src/platform/input_events.cpp), [fixed updates](../engine/src/app/engine.cpp) and [recordings](../engine/src/sim/input/recording.cpp). Compared the order of replay, input latching, menu handling and simulation. | A displayed frame can consume zero or many steps. Test edges with frame and step limits separately (R6, R8). |
| Scenes, physics, terrain and AI | [Scene phases](../engine/src/sim/scene/scene.cpp), [contacts](../engine/src/sim/physics/physics_world.cpp), [Tiled conversion](../engine/src/sim/scene/map_loader.cpp), [navigation](../engine/src/rpg/ai/nav_grid.cpp). Checked phase order, height filtering and when scene objects are removed. | Keep floor identity and vertical clearance alongside XY. Test map and navigation changes on overlapping floors. |
| Jobs, media and rendering | [Asset completion](../engine/src/sim/assets/asset_manager.cpp), [map activation](../engine/src/app/engine_map.cpp), [atlas](../engine/src/render/atlas.cpp), [GL wrapper](../engine/src/gfx), [lighting](../engine/src/render/gbuffer.cpp) and [audio](../engine/src/audio/audio_engine.cpp). Followed ownership across reload, retirement and owner-thread callbacks. | Retire GPU allocations before dropping IDs. Keep command publication and logging independent. Test repeated crossings, beyond the initial frame. |
| Gameplay | [Abilities](../engine/src/rpg/abilities/abilities.cpp), [damage](../engine/src/rpg/combat/damage.cpp), [inventory](../engine/src/rpg/items/items.cpp), [quests](../engine/src/rpg/quests/quests.cpp) and [module startup](../engine/src/rpg/project_runtime.cpp). Followed ability requests, hits and reward mutations. Checked staged inventory exchanges and optional dependencies. | Cost, hit and reward each have a distinct commit point. Preserve the regressions for full bags, canceled actions, repeated visits and disabled modules. |
| Persistence and travel | [Prepared travel](../engine/src/app/prepared_travel.cpp), [slot restoration](../engine/src/app/save_game.cpp), [rotation](../engine/src/rpg/save/campaign.cpp) and [flow](../engine/src/app/game_flow.cpp). Compared validated destinations, readable saves and playable saves. | Inspect every file a rotation can replace. Test failed requests against the still-running world (R2–R4). |
| Scripting and narrative | [Lua environment](../engine/src/script/lua_runtime.cpp), [script host](../engine/src/script/script_host.cpp), [Ink](../engine/src/rpg/dialogue/ink.cpp), [timeline](../engine/src/app/director_timeline.cpp). Inspected library selection, text loading, callback lifetime and persistent story state. | Treat native modules, projects and external authoring binaries as trusted inputs. Lua restrictions and instruction limits do not provide process isolation. |
| UI and editor | [UI](../engine/src/ui), [live HUD](../engine/src/app/live_hud.cpp), [map storage](../engine/src/editor/map_storage.cpp), [actor preview](../engine/src/editor/actor_trial.cpp), [HUD session](../engine/src/editor/hud_session.cpp). Followed user input through focus, model changes and serialized output. | Keep the game HUD independent of ImGui. Keep edits, preview state and committed data separate. |
| Builds, tools, examples and tests | Compared the [workflow](../.github/workflows/ci.yml), [project template](../templates/project), [cook commands](../tools/cook/main.cpp) and [runtime](../engine/src/app/game_project.cpp). Compared committed captures with actual process status. Reviewed the [trial record](../art/chapel/trial/RECORD.md) alongside generated content checks. | CI should exercise a real player and check its exit status. File existence, valid game data and a playable route establish different things. |

## Maintainability and remaining risks

The module split works well for changing rules, data and tools. A designer
can add a room or change an encounter without linking a new executable.
Developers can test scene rules, model transactions and render policy without
a graphics context. The most expensive changes still cross the application
layer. Prioritize the following when modifying those areas.

1. **Keep lifecycle ownership explicit.** [Engine](../engine/src/app/engine.hpp)
   joins rendering, world, UI, scripting, travel and editor state. Changing
   playtest state required 113 local Ninja steps including links. Prefer
   private, out-of-line implementations and narrower parameters for new
   services. Keep one owner responsible for detaching listeners and releasing
   GL resources before context destruction. Use repeated load, restart,
   hot reload and editor stop tests before moving that boundary.
2. **Separate policy from presentation.** The 1,314-line
   [overlay](../engine/src/editor/debug_overlay.cpp) and 1,518-line
   [G-buffer implementation](../engine/src/render/gbuffer.cpp) mix substantial
   amounts of panel or shader text with orchestration. File size is a
   maintenance signal. Extract a panel model when it needs reuse and test
   it in the headless target. Move shader sources only with variant compile
   checks and image comparisons. A broad rewrite would make the verified
   behaviour harder to compare.
3. **Share contracts.** R9 shows what happens when the cook tool maintains a
   different list from the loader. Prefer shared record builders and reflected
   fields, then test both the validator and the runtime with one example.
   A new public facade should start from an observed need in a second native
   game. The internal headers used by the current module example can change.
4. **Keep checks reproducible.** Dependency pins, minimal workflow permissions
   and explicit action inputs reduce change during a run. Tags can move and
   the template follows engine main by default. Game owners can pin its
   `ENGINE_REF`. Recheck the remaining Node 20 declaration on runner updates.

## Limits of this review

The inventory covers the baseline tree. The manual pass sampled implementation
paths and reviewed changes in context. Neither a green suite nor static
analysis proves the absence of defects. Generated code, third-party internals,
OS-specific backends and every warning were not individually audited.
No new physical GPU, controller, audio-device, artist or independent
playtest result is inferred from software rendering or automated CI.
The existing M27.5 observations remain attributed to the designer. No
shipping qualification, packaging or M28 acceptance is part of this pass.

## Follow-up static checks

Reran the same clang-tidy selection on all 23 changed C++ translation
units through R9. Comparing each file's diagnostics with its earlier
run, ignoring line and column shifts, yielded one new distinct file and
message combination. The replay status enum could occupy a byte. It is
stored once in the editor's playtest state. There is no measured storage
pressure to justify changing its representation. The increased counts
also included the logging enum in an additional translation unit and
three optional accesses in the new queue test. Each new access follows
a blocking doctest `REQUIRE` for the optional.

## Guide verification

The [engine guide](ENGINE_GUIDE.md) accompanies the implementation through
[PR #209](https://github.com/obskure00/ObskurEngine/pull/209), merged as
`c4ae041` after all 11 checks passed. The guide covers all eleven engine
source directories, six game folders and 33 tracked Python files including
the new exercise. Compared the command reference to the seven verbs printed
by the cook executable and the long options in the player, demos, cook
and placeholder generator sources. The coverage check compared names.
The following examples were exercised separately.

* [Willow Fen and Spin](../tests/guide_project.py) run in temporary project
  copies with Linux GCC dev. The first uses the four printed file blocks,
  the map edit, duplicate rejection and validation. The idle player
  stays idle. Starting directly above a lamp leaves it unlit. Visiting
  both lamps in either order lights each once and completes once. The
  native module test checks two speeds at step 30. The generic scene
  hash stayed equal across those speed edits, as expected from the
  [fields it hashes](../engine/src/sim/scene/state_hash.cpp).
* Generated starter assets, string tables, a Tiled project and a material
  preview. Generated and checked placeholder art. Exercised the three
  actor preview poses and the export workflow described under R11.
  Checked the courtyard and Chapel art, staged dusk, Millrace and
  Painterly, built both Doom trial styles and validated those five projects.
* Validated the short sidestep edit and booted its copy of Chapel for 300
  fixed steps at the title screen. This checks loading only. Replayed
  Hollow Bell for 880 steps with all 15 hashes matching. Both workflow
  policy tests passed.
* Ran all nine quality sweep cases on Mesa llvmpipe and a separate soft
  capture at width 240. Treat these as checks of the measurement process.
  They provide no new physical GPU performance evidence.

The final Linux GCC development run passed all 1,025 CTest cases,
including 312 render tests. A local check of 28 Markdown files resolved
893 relative paths and matched 155 fragment references against heading
IDs. External destinations were outside that check.

The Windows examples use the MinGW preset and PowerShell syntax. Equivalent
commands were exercised on Linux. The tutorial test places the hero directly
and cannot judge walkability, visual composition, controls or animation
feel. Release decisions and manual acceptance remain separate.
