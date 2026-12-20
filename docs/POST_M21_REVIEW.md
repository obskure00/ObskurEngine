# Engineering review after M21

Baseline [`2e0ec9c`](https://github.com/obskure00/ObskurEngine/tree/2e0ec9c) includes the Windows actor walkthrough and all 11 passing checks on the identical PR tree. The review identified and addressed 16 findings, including a defect in a rendering test. The [roadmap](ROADMAP.md#repository-review-before-m22) places remediation before M22.

## Findings and fix order

Prioritize incorrect runtime state, lost work and crashes ahead of build reliability and local maintainability improvements. Each confirmed defect needs a focused fix, a regression test, review of the diff and CI on the resulting commit. Investigations below are separate from confirmed findings.

### 1. Shortening a live animation can leave its cursor past the end

**High impact for live editing.** [Clip resolution](../engine/src/sim/anim/animator.cpp) reused a sequence position when the clip index stayed the same or directions had matching lengths. Both comparisons use the new sheet. A four-frame walk shortened to two frames kept position 3, even while paused. [Playback](../engine/src/sim/anim/animator.hpp) uses this position to select the next frame.

**Repair.** Check the cursor against the new sequence. Keep time for valid poses, otherwise choose the nearest remaining pose and clear its elapsed time. Leave completed actions complete. An empty sequence has no pose. Graph playback retains its separate timing compatibility checks.

**Evidence.** Before the change both the paused case and a simultaneous change of direction failed at the cursor assertion (3 instead of 1). The [regression tests](../tests/unit/sim/anim/animator_test.cpp) replace a sheet under a live handle and check the next frame, resumed timing and cue count. They also cover invalid positions, a missing sequence, recovery and a completed attack. The tests isolate playback and asset replacement from file polling.

### 2. Invalid world data can partially replace progress or select the wrong migration

**High impact for state restoration.** [WorldState::fromJson](../engine/src/rpg/state/world_state.cpp) promised to leave the world intact on failure. A text play time threw after replacing existing quest flags and map changes. Invalid map IDs could throw or silently select another map. The engine already preflights a temporary world before loading a slot, so the partial update was observed in the world API. [SaveFormat](../engine/src/rpg/save/save.cpp) also narrowed version numbers before checking them. In a local test, 4,294,967,297 selected migration 1.

**Repair.** Check the full version first. Parse IDs as complete unsigned 32-bit decimal strings and reject conflicting numeric keys, invalid field changes, out-of-range spawn coordinates, invalid clocks and unrepresentable signed integers. Commit all world data together after validation. Preserve listeners, default missing sections, and support the version 1 fixture. Clamp integer conversion and counter addition at the signed 64-bit limits so valid boundary values remain usable.

**Evidence.** [Unit cases](../tests/unit/rpg/world_state_test.cpp) check unchanged serialized state and an error on rejection, numeric boundaries, change counts, migration rollback and supported versions. The [slot test](../tests/render/slice_test.cpp) compares live players and world data before and after rejecting a bad ID and a wrapped version. These checks cover decoding. Recovery after a separate failure during map installation remains a distinct question.

### 3. In-flight asset replacement can suppress later file changes

**Medium impact for development.** In [AssetManager](../engine/src/sim/assets/asset_manager.cpp), a programmatic replacement invalidates pending work. A standalone check with inline decoding and a temporary text file showed that polling reported no changes after replacing the value during initial load or reload, even after the job drained and the file changed. The same replacement after load completed detected the edit.

**Repair.** When a replacement supersedes a queued decode, end the old loading state and record fresh modification times for the source and known dependencies. Keep the same handle. The obsolete completion still counts toward pending work until drained, but cannot publish its value. Dependencies first discovered by a discarded job become available only after a subsequent decode.

**Related failure.** An exception from a decoder escaped an inline load and could terminate a worker. Convert decoder exceptions into failed completions. A failed initial load publishes the placeholder. A failed reload keeps the last good value. This boundary covers the decoder, not arbitrary job or listener exceptions.

**Evidence.** Both [regressions](../tests/unit/sim/assets/asset_manager_test.cpp) failed before the change. The replacement test covers the main file during first load and an included file during reload. It checks stale completions, callback counts and the next edit. The decoder test exercises both standard and unknown exceptions and a successful retry. Both cases passed 20 consecutive runs with inline and worker decoding. The standalone check now reports exactly one change in all three timings.

### 4. Asset callbacks can observe unfinished ownership or hide queued work

**High impact for code loading assets from a listener.** A standalone check queued two text files with inline decoding. Calling `waitAll()` inside the first ready callback left the second file loading with one pending result. The outer `update()` held that result in a local vector. Since `loadNow()` waits in a loop, requesting that second file synchronously from the listener can stall the main thread. The same check showed zero references inside a generated asset's first ready callback.

**Repair.** Move completed jobs under the worker lock to a main-thread queue. Pop each result before calling out, so a nested wait can deliver the rest in order. A generated asset gets its first handle before notification. Hold a reference during asynchronous delivery and keep the published value alive through the callback. A recursive replacement stops older notifications from overwriting the new value. When releasing the final handle, remove the lookup key before calling listeners and reserve the old ID until they finish. Look up the slot again afterward because a listener may have grown the slot array.

**Listener contract.** [AssetManager](../engine/src/sim/assets/asset_manager.hpp) retains the current callback set during notification. Adding listeners takes effect on the next notification. Clearing cancels the rest of the dispatch. Mutable callbacks keep their state. The API remains main-thread only and listeners must avoid throwing or recursively triggering themselves without a stopping condition.

**Evidence.** A nested wait test originally left one job pending and delivered files in the order A, C, B. The [six new cases](../tests/unit/sim/assets/asset_manager_test.cpp) check A, B, C order, delivery counts, dropping the last external handle, replacement during notification, registration and clearing in each callback type, reacquiring the same path and delayed reuse of the old ID. All 40 assertions passed in a local harness with the tests and asset manager compiled under AddressSanitizer and UndefinedBehaviorSanitizer. Supporting libraries in that harness used the normal development build.

### 5. An unreadable preference file can abort startup

**High impact for affected profiles.** On Linux, launching the minimal project with a temporary preference folder containing a directory named `settings.json` or `bindings.json` aborted with a file stream exception in both runs. The [settings loader](../engine/src/app/engine_settings.cpp), slot loader and save menu all used throwing reads. Settings writes truncated the previous file and checked the stream before closing it.

**Repair.** Use a [regular file reader](../engine/src/core/local_file.hpp) with checked block reads for preferences, slot loading, the save menu and editor slot inspection. A missing first-run file is normal. An unreadable preference logs a warning, leaves current values in place and allows the other file to load. Reuse the [slot writer](../engine/src/rpg/save/save.cpp) for preferences. It writes and closes each temporary file before renaming it over its destination. Reject existing non-regular destinations and staging paths, including symbolic links.

**Evidence.** All three original [regressions](../tests/render/settings_test.cpp) failed before the repair. The two directory launch cases now log a warning and run the minimal game. Tests cover each valid sibling, blocked staging, retry, restart, empty and multi-block files, slot rejection with unchanged world data and opening the load menu. A [writer test](../tests/unit/rpg/world_state_test.cpp) verifies that a redirected file stays unchanged on hosts supporting symbolic link creation. The editor inspector uses the same reader and has no separate manual UI check.

**Limits.** Atomic replacement applies to one file at a time. If the bindings write fails, settings may already have been saved. The writer assumes a single writer in a trusted preference directory. A preflight type check cannot protect against a concurrent filesystem change. Regular `.tmp` files are reserved for staging. The tests simulate blocked writes and do not establish power-loss durability.

### 6. Player startup errors can return success to scripts

**Medium impact for automation.** The player printed `no game.json` when launched against an empty directory, initialized the renderer and exited with status zero. A project with statuses enabled and stats disabled also exited successfully despite the rejected configuration. [Player startup](../engine/src/app/game_project.cpp) queues the same quit event as closing a window, which the [SDL entry point](../engine/src/app/entry.cpp) treats as success.

**Repair.** Reject a missing project, missing asset directory argument and an unreadable or invalid manifest before setting up the window. A native module may also signal startup failure before or after installing the scene. The SDL host checks the result before replay or the first frame and returns failure. Normal quit behavior stays unchanged. See [startup errors](PROJECT_RUNTIME.md#startup-errors) for the application and native hook contracts.

**Evidence.** Before the repair, the stock player with no arguments and both players with a missing start map returned 0. The [process test](../tests/render/player_startup.cmake) runs 11 launches covering argument and manifest errors, missing maps and successful stock and native projects. It checks the exit code, diagnostics and the absence of OpenGL initialization messages for preflight errors. [Hook tests](../tests/render/project_test.cpp) exercise a rejected descriptor and failure on either side of map installation. In a separate Linux run, a missing project returned 1 with a single error and Millrace ran two steps and returned 0. Failures discovered only after creating the engine can still briefly open a window.

### 7. Build workflows inherit repository defaults and track moving action tags

**Preventive maintenance.** The [engine](../.github/workflows/ci.yml) and [game template](../templates/project/.github/workflows/ci.yml) inherited repository token defaults and retained credentials after all six checkout steps. The build jobs have no step that pushes to the repository. Four actions tracked moving major version tags. This was a configuration finding. No misuse was observed.

**Repair.** Request read access to repository contents and disable credential persistence on checkout. Pin checkout v4.4.0, upload-artifact v4.6.2, msvc-dev-cmd v1.13.0 and setup-msys2 v2.35.0 to their full commit IDs. For upgrades, compare the release tag with the commit published by the upstream repository, review the changes and update the pin and version comment together. Keep the two workflows on the same checkout version.

**Evidence.** Each major tag was resolved against the upstream Git repository and matched the indicated release commit. The [workflow tests](../tests/ci_workflows.py) failed on both previous workflows and passed after the repair. Run with `python3 tests/ci_workflows.py` and PyYAML. The Linux GCC release job runs this check. Comparing the parsed workflows against the originals verified that the triggers, matrix, concurrency policy and existing checks were preserved. A new game generated locally received the template workflow byte for byte, passed validation and ran 300 steps. CI checks the copied file too.

**Limits.** The generated game's own workflow has not been run on a separate repository. The game still chooses its engine revision through `ENGINE_REF` and defaults to `main`. Most CMake dependencies use exact release tags with shallow Git clones. Those tags and runner packages are separate from action pins.

### 8. Restoring a different map can read it twice across scene teardown

**High impact for live editing and save recovery.** [Slot restoration](../engine/src/app/save_game.cpp) validated the destination map with a temporary handle. When no other owner held that map, the handle expired immediately. Loading the map again after clearing the current scene could then fail if an editor moved the file. The loader also accepted extra or out-of-range position components and silently converted some malformed random generator states.

**Repair.** Keep the validated map alive through installation so the existing lookup returns the same asset. Party members and persistent spawns now use one [position decoder](../engine/src/rpg/save/save.cpp) for three finite float coordinates. A saved random generator must have two unsigned 64-bit words and the odd increment used by the engine. A missing snapshot still preserves the current generator.

**Evidence.** A [temporary map test](../tests/render/slice_test.cpp) moves the source file on its first ready notification. Before the fix the second read failed. The test checks one delivery, party size, world flags and the next step. A separate test checks player identity and serialized data after rejecting invalid coordinates, malformed generator state and a missing map. It also checks the largest unsigned state and omitted snapshots. [Unit tests](../tests/unit/rpg/world_state_test.cpp) exercise exact float limits, non-finite numbers, wrong types and shape. This closes the second-read failure window. It does not provide general rollback for exceptions during arbitrary scene callbacks.

### 9. Invalid or very large experience values can change character progression

**High impact for saved progression.** [Slot decoding](../engine/src/app/save_game.cpp) converted level and XP before checking the source values. Negative, fractional or oversized values could replace a valid character. In [progression](../engine/src/rpg/stats/stats.cpp), awarding XP near the signed limit could overflow. A standalone check found that an uninitialized stat block reported two levels gained while staying at level one. A finite cost of `1e24` rounded to a one-point requirement on Linux, and the class growth parser accepted infinity.

**Repair.** Check positive integer levels and nonnegative integer XP against their destination ranges before installing the party. Ignore awards without a stat sheet, reject non-finite class growth and bound the evaluated level cost before rounding. Spend XP from an unsigned total large enough for two nonnegative signed amounts. Each cost is evaluated once per level. Keep the remainder below the next cost and discard surplus at the cap.

**Evidence.** Two [unit cases](../tests/unit/rpg/stats_test.cpp) and a [save restoration case](../tests/render/slice_test.cpp) failed on the previous tree. The unit tests check missing definitions, invalid growth, ordinary rounding, extreme costs and five points left over after an award crosses the signed limit. The restore test checks unchanged player handles and serialized state on rejection, then round-trips the largest representable level and XP. The save format has no class-specific cap. The progression curve applies its cap when awarding experience.

### 10. A malformed status can resume with invalid stacks or an extra tick

**High impact for saved combat state.** The [party decoder](../engine/src/app/save_game.cpp) accepted a modifier kind of 256 as flat, duplicate poison entries and an already elapsed tick interval. The old loader accepted 16 of 22 malformed snapshots in a temporary Hollow Bell project. A successful load replaces the scene, so this could also discard unsaved progress.

**Repair.** Check stat pairs and modifier and effect tuples before converting their values. Require a stat block for modifiers and effects. Reuse the compiled status library when present. [Restoring a status](../engine/src/rpg/stats/status.cpp) checks the current stack rule, tick interval, remaining time and application order before appending. Keep the small negative remainder that can occur when a tick fires within the simulation's time tolerance. If the order counter reaches its maximum, compact the active order before adding a new effect.

**Evidence.** The [save test](../tests/render/slice_test.cpp) checks that rejection preserves the live player and serialized scene. A valid save taken halfway to the first poison tick resumes at 30 HP, reaches 27 after three more simulation steps and expires without a second tick. The attack modifier survives once. The [native tests](../tests/unit/rpg/status_test.cpp) also cover non-finite times, missing definitions, stack caps, application order and the full-width counter boundary.

**Limits.** Saves still store modifiers separately from their sources. This checks structure and timing, without reconstructing the origin of each bonus. A saved effect whose stack count or tick phase no longer fits edited definitions requires the original compatible records to load.

### 11. Invalid inventory counts can change balances or lose goods

**High impact for saved items and trades.** The [inventory reader](../engine/src/rpg/items/items.cpp) accepted 14 of 16 invalid examples, including negative quantities, balances above the signed limit and the same item in both a slot and the purse. A string capacity threw an exception. Large stack totals and currency additions could overflow, and a sale removed the item before checking whether the payment fit.

**Repair.** Validate the complete inventory before replacing the bag. Require nonempty IDs and positive counts that fit each destination type. Reject saved capacities below occupied slots. A native request to shrink a bag stops at the number of occupied slots. Return uncredited currency as excess. Keep the full signed 64-bit balance and cap integer queries and party-wide totals at the largest representable `int`. Check payment space and stock before accepting a sale. Compare the restock deadline without subtracting two arbitrary saved dates.

**Evidence.** The [inventory cases](../tests/unit/rpg/items_test.cpp) preserve the original bag on all 16 failures, round-trip a resized bag and exercise partial currency credit. [Shop tests](../tests/unit/rpg/shop_test.cpp) cover a refused sale, an exact fit after spending one coin, stock bounds and extreme dates. The [quest test](../tests/unit/rpg/quest_test.cpp) checks collection progress across two inventories. An isolated Linux run compiled these three test files and the three changed implementations with UndefinedBehaviorSanitizer. All 18 cases and 950 assertions passed. Supporting libraries used the normal development build.

**Limits.** Reading the bag alone does not consult game records. A valid number may still exceed an item's authored stack size. Record compatibility and partial reward notifications are separate checks below.

### 12. Carried items can outlive incompatible record changes

**High impact for players and live editing.** The slot loader and live record validator both accepted a stack above the new limit, a currency in an item slot and a regular item in the purse. Legacy cleanup removed only an integer query's worth of a missing currency, leaving part of a large balance behind.

**Repair.** [Inventory](../engine/src/rpg/items/items.cpp) now checks each carried stack and purse entry against the candidate records. Both [slot loading](../engine/src/app/save_game.cpp) and [live editing](../engine/src/app/engine_map.cpp) run the same check before publishing. Projects with stats disabled retain their legacy missing-item policy and remove whole obsolete stacks and balances. An incompatible known record still rejects the save. There is no automatic conversion between a stack and a purse balance.

**Evidence.** The [save tests](../tests/render/slice_test.cpp) and [live edit test](../tests/render/travel_test.cpp) failed on the old code. The new checks cover five rejected snapshots, a full stack and maximum balance, v1 migration, five rejected edits, a compatible edit and equipment slot validation. The isolated Linux run passed all 19 cases in the two test files with the affected implementations and tests compiled under UndefinedBehaviorSanitizer. Supporting libraries used the regular development build.

### 13. Quest pickup events can overstate a partial reward

**Medium impact for event consumers.** [Quest completion](../engine/src/rpg/quests/quests.cpp) reported two potions and 50 coins when the inventory could only accept one potion and two coins. A script or display consuming those events could disagree with the inventory.

**Repair.** Subtract the quantity returned by the inventory from the attempted award. Emit one pickup for each positive amount credited. Report a shortfall through the tracker’s issues, including a zero award. Quest completion and the existing one-million-unit award limit are unchanged. Excess rewards are not queued or dropped into the scene.

**Evidence.** The [quest test](../tests/unit/rpg/quest_test.cpp) compares event recipients, item IDs and quantities to actual changes with enough room, partial room and no room. The old code failed both partial quantity assertions and both shortfall checks. All six quest cases passed under UndefinedBehaviorSanitizer with the quest implementation and its test file instrumented.

### 14. A reader can throw when a directory replaces a file

**High impact for the load menu and content pipeline.** On Linux, `obskur_cook tiled-project --check` aborted when the requested file was a directory. Tests also reproduced file stream exceptions in shader loading, PNG loading and translation checking. The load menu uses the same PNG path for optional slot thumbnails.

**Repair.** Move the [checked file reader](../engine/src/core/local_file.hpp) from the app to core. Share block reads between text and binary data. Use it for VFS bytes, local PNGs, disk shaders, Tiled comparisons, Ink and Aseprite comparisons, translation tables and source scans. Report unreadable translation inputs instead of silently treating them as empty files.

**Evidence.** Three tests threw before the fix. All 24 cases in the initial isolated regression run passed with the affected reader code and tests instrumented under UndefinedBehaviorSanitizer. Tests check files of zero bytes, one exact block and multiple blocks, including zeros and high bytes. The [CLI test](../tests/unit/cook_paths.cmake) requires an ordinary error exit for a missing, non-file or stale project, and success for a matching generated file. The Aseprite test uses a stand-in exporter on supported hosts.

**Limits.** This addresses ordinary read failures. It does not guarantee a consistent snapshot if another process rewrites a file mid-read. The editor still expects trusted local content.

### 15. Failed project creation and cooking can leave unusable output

**High impact for authoring.** A malformed template caused `obskur_cook new --title` to fail after copying a broken manifest into the destination. Retrying then failed because the folder was occupied. Without a title the same template bypassed parsing. A strict translation check could report failure after replacing valid translations. Direct Tiled and locale writes also truncated existing files before write completion.

**Repair.** [Project creation](../tools/cook/validate_project.cpp) checks the manifest and encodes the title before copying, rejects destinations inside the template, and stages a new project in a sibling directory ending in `.obskur-new`. Rename publishes the copy. Only staging directories created by that invocation are eligible for cleanup. Retitling reserves `game.json.tmp`. [Locale output](../tools/cook/strings_cook.cpp) checks every locale name before writing. The [CLI](../tools/cook/main.cpp) skips output on failed translation checks. Locale, title and Tiled writes use the existing per-file close and rename helper.

**Evidence.** [Project tests](../tests/unit/tools/validate_project_test.cpp) cover malformed manifests, overlap, occupied staging paths, retries and existing empty destinations. [Translation tests](../tests/unit/tools/cook_strings_test.cpp) cover invalid filenames, blocked writes and a regional locale. The [CLI test](../tests/unit/cook_paths.cmake) compares previous file contents after a failed Tiled write and a rejected strict translation check. On Unix it also checks cleanup after a failed retitle of a linked manifest and retries in the same location. A separate Linux scratch project passed validation and ran for 300 fixed steps after two failed attempts. All 11 cases in the two affected unit test files passed with those tests and the project and locale implementations instrumented under UndefinedBehaviorSanitizer.

**Limits.** Use trusted directories with one writer. Existing empty destinations are populated in place to preserve their identity. A late copy failure there can leave files to clean up. A batch of locale files can be partly updated if a later write fails. There is no power-loss guarantee.

### 16. A palette test used the wrong graphics context

**Medium impact for test reliability.** The [dithering test](../tests/render/palette_test.cpp) created a second engine for an offset view, then drew the original view again while the second OpenGL context was current. Both image comparisons passed on Mesa despite invalid GPU timer queries. This was a test fixture problem. The normal player uses one engine.

**Repair.** Move the same camera eight pixels, compare overlapping world pixels, return the camera to the original position, clear the palette and compare against the original full frame. Check the GL debug error count across the entire sequence.

**Evidence.** Adding just the error assertion to the previous test reproduced 14 errors on Linux with Mesa llvmpipe. The corrected test passed both image comparisons with zero errors. All 234 render cases passed in one process without GL API errors. On builds or drivers without KHR_debug the counter is inactive and the image assertions still run.

## Inventory and coverage

The baseline has 1,138 tracked files. Counts below cover each file once. A successful parse or build establishes one type of coverage only. Manual review sampled the implementation paths described here and in the cross-module follow-up.

| Area | Files | Evidence and remaining work |
|---|---:|---|
| Engine | 326 | 323 files under `engine/src`, two public headers and one build file. Reviewed sprite playback and the graph and saddle paths. Checked asset delivery, save restoration, inventory and progression as described above. Traced scene ownership, simulation and presentation boundaries. |
| Applications and tools | 49 | 33 app files and 16 tool files. Checked demo assumptions, project creation, validation and failed output writes. |
| Games, templates, assets and art | 290 | 140 game files, 19 template files, 95 assets and 36 art files. Checked project references, content formats, sample validation and startup. |
| Tests | 444 | 174 C++ source and header files plus fixtures, projects, goldens, scripts and build rules. Added failure cases and checked the fixes in unit, render and command-line suites. |
| Build, dependencies and repository settings | 22 | Seven root files, six CMake files, one workflow and eight third-party files. Checked local dependency revisions, CI permissions and workflow configuration. The template has its own workflow. |
| Documentation | 7 | Checked local links and sampled architecture, runtime and walkthrough claims. |

**Cross-cutting checks.** All 355 tracked C++ translation units appear in the Linux development compilation database. Clang-Tidy 19 completed all 355 without a processing error. This was a rolling pass during the first two repairs. It used the Linux developer build, selected bug-prone and performance checks, slicing, redundant expressions and misleading indentation. The pass excluded easily swapped parameters, narrowing conversions and exception escape. It does not cover every compiler or build configuration.

There were 840 distinct warning lines after deduplicating repeated header diagnostics. Tests accounted for 708, the engine 110, applications 16, tools five and a third-party wrapper one. Of 704 optional-access warnings, 665 were in tests. Diagnostics require manual triage. For example, the optional regions in [demo M1](../apps/demos/demo_m1/main.cpp) are both checked before the draw loop despite an unchecked-access warning. Similarly, shader callers use `ok()` to check the optional result and the editor checks `editable()` before serialization. The remaining warnings have not all been adjudicated. Do not equate warning count with defect count.

The inventory parsed all 213 JSON, Tiled map, tileset and project files with duplicate-key detection. All 20 Python files parsed, 19 Lua files compiled without execution and the Tiled JavaScript extension passed syntax checking. Both string tables have consistent column counts after skipping comment lines. All 280 PNGs decoded and five WAV files yielded their declared sample data. Three videos were probed for stream metadata and three Aseprite files checked for their file signature. These checks do not establish gameplay correctness, visual quality or platform compatibility.

## Structure and maintainability

- **Keep the simulation boundary.** A scan of direct quoted includes resolved under `engine/src` found no cross-module cycle at the top directory level. Simulation includes core, and RPG code depends on simulation and core. Rendering and platform headers stay outside those two layers. This check excludes transitive dependencies through external libraries.
- **Limit the cost of header changes.** `sim/scene/scene.hpp` has 135 direct includes across tracked sources. `app/engine.hpp` has 39 and is 983 lines long. Use forward declarations where ownership permits and keep scene-independent helpers in narrower headers. Check rebuild scope and preserve the public API when moving code.
- **Split by responsibility when changing behavior.** The 1,518-line G-buffer implementation and 1,273-line debug overlay mix several passes or panels in single files. Keep resource lifetime with the owner and move independently testable policies or panels out when their behavior changes. File length alone is insufficient reason to rewrite them.

## Cross-module follow-up

These are targeted checks against the reviewed tree. A successful automated test is evidence for its exercised path only.

- **Scene and script lifetime.** Traced deferred removal in [Scene](../engine/src/sim/scene/scene.cpp), its registry signal disconnection and [script task dispatch](../engine/src/script/script_host.cpp). Script delivery swaps queued events into local storage. Task resumption uses indices and retains tasks appended during a resume. The scene's destruction queue checks entity validity. New script bindings should preserve those boundaries.
- **Audio and UI.** Checked [audio teardown](../engine/src/audio/audio_engine.cpp), partial initialization of the reverb chain, and [UI close and pop handling](../engine/src/ui/screen.cpp). Voices are released before buses and the engine. Widget callbacks in the options and game flow menus request deferred removal. The load menu clears the stack from its transition callback. Local runs use dummy audio and establish no physical device or listening evidence.
- **Rendering and editor.** Traced shader preprocessing, atlas allocation, GL label lengths, heightfield snapping, palette parsing, geometry preview and document serialization. The GL calls take explicit byte counts, half the heightfield is an exact integer, and the editor checks editability before serializing. Keep checking these assumptions when changing the relevant APIs. Software rendering does not establish GPU performance.
- **Build and tools.** [Dependency declarations](../cmake/Dependencies.cmake) use named releases and a full revision for stb. Shallow release tags can move. Record resolved versions for reproducible builds. The review tested project creation and validation with scratch projects and compared generated Tiled settings. Finding 15 covers failed output writes.
- **Scope.** The static inventory is repository-wide. These manual checks sample cross-module paths and do not establish complete warning triage, independent review or a comprehensive security assessment.

## Review outcome before M22

The [roadmap](ROADMAP.md#repository-review-before-m22) links one PR per remediation. The initial inventory was taken at `2e0ec9c`. The follow-up pass at `0dba1ad` covered all 1,143 tracked paths, including the added review log, tests and workflow check. The last two repairs modify existing files.

- **Content and documentation.** All four projects in `games/` validated without warnings. Courtyard, courtyard dusk and river each ran for 120 hidden steps. Hollow Bell waited at its title screen on a plain launch, so the separate 880-step replay and the render test through credits provide the gameplay check. The projects use the same launch and validation commands documented in the walkthroughs. All 229 relative Markdown path references found in tracked documentation resolved on disk. The path check excludes anchors and remote URLs.
- **Dependencies.** All 12 local FetchContent checkouts matched the named revisions in [Dependencies.cmake](../cmake/Dependencies.cmake). Eleven were exact release tags. The stb checkout matched the full commit. This verifies the local build inputs, without auditing upstream implementations, proving that tags will stay fixed or testing alternate system packages.
- **Maintenance.** The module split supports further gameplay work. Keep new combat rules in the headless RPG layer, share validation between player and tools, and test state transitions without a renderer where possible. The review moved checked file reads into core and consolidated inventory checks so the slot loader and live editor agree. Large shared headers and presentation files remain candidates for incremental refactoring as their responsibilities change.
- **Residual risk.** The review covers the identified failures and documented paths. It cannot establish the absence of other defects. Remaining static warnings, device-specific sound and graphics, concurrent writers and power loss require separate evidence. The shipping milestone remains M28.
