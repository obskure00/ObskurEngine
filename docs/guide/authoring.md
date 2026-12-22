# Author and debug content

[Guide](../ENGINE_GUIDE.md) · [Presentation](presentation.md) · [Next — tools](tools.md)

Use `obskur_player` from a development build. Press **F1**. Work on
a disposable copy of a loose project. Changes saved in an editor panel
can write directly to the files that supplied the scene. A live ECS
inspection, a saved authoring document and a user save slot are three
different kinds of state. Check which one you are changing.

## Choose a workspace

| Task | Where to start | Source and working example |
|---|---|---|
| Select objects, stamp geometry, place prefabs | World | [Workspace](../../engine/src/editor/world_workspace.cpp) and [Cinder Orchard](../../art/courtyard/README.md) |
| Find a runtime object and trace a field | Entities and Inspector | [Overlay](../../engine/src/editor/debug_overlay.cpp), [reflection](../../engine/src/sim/scene/inspect.cpp) |
| View passes and change illumination | Viewport, Environment | [Lighting integration](../../engine/src/app/engine_lighting.cpp), [orchard exercise](../../art/courtyard/README.md#relight-the-orchard) |
| Check an animation, marker or effect | Animation timeline and effect controls | [Animation](../../engine/src/editor/animation_timeline.cpp) and [effect editor](../../engine/src/editor/effect_editor.cpp) |
| Edit tables and trace references | Database | [Record forms](../../engine/src/editor/record_panel.cpp) |
| Compare an enemy and target | Database → Actor trial | [New caster](../../games/belfry/README.md#try-a-new-caster-in-the-editor) |
| Check stage order and knots | Database → Quest flow | [Quest panel](../../engine/src/editor/quest_panel.cpp), [Reed Road](../DESIGNER_WALKTHROUGH.md#the-reed-road) |
| Position meters and bind live values | HUD layout | [Panel](../../engine/src/editor/hud_panel.cpp) and [bindings](../ARCHITECTURE.md#177-live-hud-bindings) |
| Sequence actions, dialogue and sound | Timeline | [Cue editor](../../engine/src/editor/timeline_panel.cpp) |
| Manipulate a running game or capture a failure | RPG tools and Console | [Commands and panels](../../engine/src/app/rpg_tools.cpp) |

## Make a path, then check it in play

1. Open a copy of `games/river`. Use **World** to choose the floor and a
   target layer. A prefab goes on an object layer of class `Entities`.
   Use **Drop here** in the hierarchy and drag the prefab into the
   canvas. The grid rounds X and Y. Set **Drop plane Z** before placing
   on raised ground. The drop plane determines the inverse projection.
2. In **Geometry**, choose a brush and its rectangle in cells. Click the
   upper-left cell. A top tile supplies art, a height difference creates
   a drop, and a collision outline blocks travel. Painting a cliff face
   alone changes appearance. Follow the [two-tile path extension](../../art/courtyard/README.md#extend-the-path-on-windows)
   to check automatic borders. Undo the whole stamp, redo it and save.
3. Inspect the red cells on the navigation plan. The default preview
   agent has radius 4, height 24 and step-up 4. Dynamic actors and
   game-specific links can change the actual route. Check it in play.
4. Use **Play spawn** for a known start or right-click the canvas for
   **Play cursor**. A temporary project opens in a second player. Choose
   New game there if appropriate. The source simulation pauses. **Stop**
   ends the preview and discards the temporary state.
5. For a lighting edit, select a lamp in the preview's World hierarchy.
   Adjust intensity and use **Propose lamp**. After stopping, check the
   ID and value and use **Apply lamp** or **Discard lamp** in the source
   window. Only the last proposal on the starting map can return. Apply
   updates the working copy. Save to persist it.

When a foreground sprite obscures a selectable anchor, use the hierarchy.
For larger structures read the [kit rules](../ARCHITECTURE.md#modular-structures)
and [interior rules](../ARCHITECTURE.md#interiors-and-overlapping-floors).
Use [detail brushes](../ARCHITECTURE.md#detail-brushes) for clusters and an
exclusion mask for a clear path. Keep the cover seed stable before and
after edits when comparing placement.

### What Save means

[MapDocument](../../engine/src/editor/map_document.hpp) holds the authoring
tree. [MapSession](../../engine/src/editor/map_session.hpp) groups commands
and selection into undoable snapshots. Duplicate assigns fresh IDs. A
surviving typed reference can block deletion. History consumes memory
per snapshot. Keep documents small enough for the intended workflow.

A star indicates an unsaved edit. A read-only document needs an external
tool or a supported source format. If the disk copy changed independently,
preserve both copies and reconcile them before saving. Follow the
[recovery rules](../ARCHITECTURE.md#172-transactions-and-recovery).
When editing Tiled externally, preserve relative tileset paths, orientation,
object IDs and object classes. Reopen and validate before continuing.

## Add a quest that can be solved two ways

Use [the exact files and Windows procedure](../DESIGNER_WALKTHROUGH.md#prepare-a-copy-on-windows)
to add Nera to a copy of Hollow Bell. The original `games/sample` must
remain usable for recorded replay. A copy error about an existing
destination protects prior work. Start with a fresh directory name.

1. Follow the NPC record to its Ink story and knot. In **Database → Form**
   inspect the quest's stage list and its reward. Follow **Relationships**
   in both directions. A field inherited from a base belongs to that
   base until overridden. Use **Preview rename** before changing an ID.
2. In **Quest flow**, trace stages and check knots. The example's
   `any` objective accepts defeating a slime or making a truce. Change
   an item reference in the scratch copy to an unknown ID. Use the
   validation issue to return to the form, restore the ID, validate
   again and rerun the trace.
3. Test the truce with and without a potion. Test the combat branch
   from fresh progress. Return to the merchant after completion and
   check the reward cannot be claimed twice. Save, restart and repeat.
   Links built in Lua or Ink can be invisible to a static reference graph.

Use **Actor trial** separately when debugging combat. Select the enemy,
level, class, equipment and opposing faction. Follow the chosen brain
and ability into their forms. Run it again after changing a definition.
The [trial](../../engine/src/editor/actor_trial.cpp) exercises rules in
isolation. It cannot establish whether a real player can read an animation.

## HUD and narrative timing

Open **HUD layout** in a copy of `games/belfry`. Use **Example**, then
**Data** for empty, full, long text and missing icon samples. Change an
instance's **Binding** separately from its shared frame. Save `hud.json`
beside `game.json`. Close menus and compare the live result. If the
project had no layout, the empty editor creates no file until Save.
See [layout history and limits](../ARCHITECTURE.md#176-hud-layout-editor).

In a new game in Hollow Bell's town, open **Timeline**, load `welcome`
with **Open / new** and choose **Play in game**. Close F1, listen for
the bell and skip on a second attempt. Check Mira still offers the
appropriate conversation. To author a sequence choose a fresh lowercase
ID, select a track, set a start tick, add a cue and inspect its duration.
Save writes `timeline-<id>.json` in the project root. **Recover** requires
a matching original. Follow [the timeline contract](../ARCHITECTURE.md#1711-cutscene-and-sound-timeline)
for skip behaviour and track limits. Keep irreversible rewards in a
guarded game rule that survives a skip.

## Debug one symptom at a time

* **Wrong state.** In RPG tools inspect World state, Quests and Dialogue.
  Watch a flag before and after the triggering event. Compare the save
  with the live state. A temporary console change can be useful to
  isolate a branch. It may invalidate the original replay.
* **Wrong timing.** Compare frame statistics with fixed steps, inspect
  the clip tag, contact marker and ability window, and test both a fast
  and slow presentation rate. The animation timeline and narrative
  timeline edit different data.
* **Wrong picture.** Use the Viewport to isolate depth, lighting and
  the final image. Inspect material channels and check the selected floor.
* **Testing a hypothesis.** On a scratch copy of the sample, use
  `/time 18`, `/give potion 2`, `/set crypt.lever true` or
  `/warp maps/crypt.tmj start`. Other commands include `/level 5`,
  `/god on`, `/stage crypt search`, `/teleport 106 54` and `/killall`.
  These change the running game. Document every intervention.
* **Reproducing a failure.** F5 writes a development quick save, F9
  loads it and F8 requests a [playtest report](tools.md#playtest-reports).
  Keep revision, project edits, inputs and the initial preference state
  together. Review saves, logs and screenshots for personal information
  before sharing them.
