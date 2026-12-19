# Engineering review after M21

Baseline [`2e0ec9c`](https://github.com/obskure00/ObskurEngine/tree/2e0ec9c) includes the Windows actor walkthrough and all 11 passing checks on the identical PR tree. This review is in progress. The [roadmap](ROADMAP.md#repository-review-before-m22) places remediation before M22.

## Findings and fix order

Prioritize incorrect runtime state, lost work and crashes ahead of build reliability and local maintainability improvements. Each confirmed defect needs a focused fix, a regression test, review of the diff and CI on the resulting commit. Investigations below are separate from confirmed findings.

### 1. Shortening a live animation can leave its cursor past the end

**High impact for live editing.** [Clip resolution](../engine/src/sim/anim/animator.cpp) reused a sequence position when the clip index stayed the same or directions had matching lengths. Both comparisons use the new sheet. A four-frame walk shortened to two frames kept position 3, even while paused. [Playback](../engine/src/sim/anim/animator.hpp) uses this position to select the next frame.

**Repair.** Check the cursor against the new sequence. Keep time for valid poses, otherwise choose the nearest remaining pose and clear its elapsed time. Leave completed actions complete. An empty sequence has no pose. Graph playback retains its separate timing compatibility checks.

**Evidence.** Before the change both the paused case and a simultaneous change of direction failed at the cursor assertion (3 instead of 1). The [regression tests](../tests/unit/sim/anim/animator_test.cpp) replace a sheet under a live handle and check the next frame, resumed timing and cue count. They also cover invalid positions, a missing sequence, recovery and a completed attack. The tests isolate playback and asset replacement from file polling.

## Inventory and coverage

The baseline has 1,138 tracked files. Counts below cover each file once. A successful parse or build establishes one type of coverage only. Manual review and follow-up checks remain open for the areas listed below.

| Area | Files | Evidence and remaining work |
|---|---:|---|
| Engine | 326 | 323 files under `engine/src`, two public headers and one build file. Reviewed sprite playback and the graph and saddle paths. Next check asset lifetimes, save and reload, scene ownership, simulation and presentation boundaries. |
| Applications and tools | 49 | 33 app files and 16 tool files. Check demo assumptions, project creation, validation and interrupted output writes. |
| Games, templates, assets and art | 290 | 140 game files, 19 template files, 95 assets and 36 art files. Check the authoring workflow, project references and what the sample projects demonstrate. |
| Tests | 444 | 174 C++ source and header files plus fixtures, projects, goldens, scripts and build rules. Check failure paths, configurations and coverage of the fixes. |
| Build, dependencies and repository settings | 22 | Seven root files, six CMake files, one workflow and eight third-party files. Inspect dependency pinning, build isolation, CI permissions and configuration coverage. The template has its own workflow. |
| Documentation | 7 | Compare architecture, runtime and walkthrough claims with implemented behavior. |

**Cross-cutting checks.** All 355 tracked C++ translation units appear in the Linux development compilation database. A Clang-Tidy 19 pass is in progress. Diagnostics require manual triage. For example, the optional regions in [demo M1](../apps/demos/demo_m1/main.cpp) are both checked before the draw loop despite an unchecked-access warning.

The inventory parsed all 213 JSON, Tiled map, tileset and project files with duplicate-key detection. All 20 Python files parsed, 19 Lua files compiled without execution and the Tiled JavaScript extension passed syntax checking. Both string tables have consistent column counts after skipping comment lines. All 280 PNGs decoded and five WAV files yielded their declared sample data. Three videos were probed for stream metadata and three Aseprite files checked for their file signature. These checks do not establish gameplay correctness, visual quality or platform compatibility.

## Structure and maintainability

- **Keep the simulation boundary.** A scan of direct quoted includes resolved under `engine/src` found no cross-module cycle at the top directory level. Simulation includes core, and RPG code depends on simulation and core. Rendering and platform headers stay outside those two layers. This check excludes transitive dependencies through external libraries.
- **Limit the cost of header changes.** `sim/scene/scene.hpp` has 135 direct includes across tracked sources. `app/engine.hpp` has 39 and is 983 lines long. Use forward declarations where ownership permits and keep scene-independent helpers in narrower headers. Check rebuild scope and preserve the public API when moving code.
- **Split by responsibility when changing behavior.** The 1,518-line G-buffer implementation and 1,273-line debug overlay mix several passes or panels in single files. Keep resource lifetime with the owner and move independently testable policies or panels out when their behavior changes. File length alone is insufficient reason to rewrite them.

## Next review passes

1. Trace queued work, callbacks and reloads through the asset manager and scene lifecycle. Verify that a stale job cannot suppress future updates.
2. Check saved state, project settings, authoring data and recovery from interrupted writes. Test failures against temporary projects.
3. Review simulation, RPG state, scripting, audio, rendering, UI and editor lifetimes and validate findings against focused tests.
4. Review the build and template, dependency updates, CI configuration, sample content and documentation. Record remaining limitations and rerun the affected suites before M22.
