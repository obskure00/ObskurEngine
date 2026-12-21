# The Silent Chapel · production brief

This is the M27.1 prototype record. For the current art sources and review, see the [Classic pass](CLASSIC.md).

[Play the current campaign](../../games/chapel/README.md) · [Review the original courtyard](../courtyard/README.md#bell-warden-review)

Rill's brother rang the bell during a flood. Someone removed his name and
the other victims from the burial register. Sedge carries their page back.
The Warden swore to guard an empty book. What ends that oath?

Aim for **5–8 minutes** on a first visit with reading, trading and exploring,
and **2–4 minutes** on a replay. These are design targets. The prototype
has short distances, temporary sprites, one fight and no trading yet.

## Decisions and route

| Location | Action and consequence | Persistent fact |
| --- | --- | --- |
| Orchard | Accept Rill's page to start *A page of names*. Refusal leaves the offer open. | `chapel.page` |
| Nave | The Scribe explains the oath. Promise to restore the names or challenge the Warden. Repeating the conversation recalls the promise. | `chapel.chosen` and exactly one of `mercy` or `challenge` in the same namespace |
| Crypt, restoration | Read at the bell. The Warden steps aside alive. | `chapel.free` |
| Crypt, challenge | Break the oath by defeating the Warden. The bell cannot skip this fight. | `chapel.free` |
| Cloister | Cross after releasing the oath. The bell sounds on the first valid crossing. | `chapel.returned` |
| Orchard | Rill hears his brother or mourns the broken oath. Take one seal and see credits. | `chapel.delivered`, then the quest grants `chapel.done` |

The four Tiled maps share the same eastbound path. Backtrack through the west
doors in the nave, crypt and cloister. Early exploration grants no ending.
The Ink source owns the choice, the quest records own the reward and Lua
connects interaction, combat, return and credits. The stock player runs all
of them. The [M27.4 walkthrough](../../games/chapel/README.md#walkthrough) covers
the later merchant, recovery, accessibility settings and epilogues.

## Prototype plates

These are 240×135 world captures from the player test. Look for the courier to
the left, a lit gate on the right, the Scribe between the lamps, a clear gap
between bell and Warden, and trees framing the return path.

| Orchard | Approach | Nave |
| --- | --- | --- |
| ![Rill and Sedge](prototype/orchard.png) | ![Gate](prototype/approach.png) | ![Scribe](prototype/nave.png) |

| Crypt | Cloister |
| --- | --- |
| ![Bell and Warden](prototype/crypt.png) | ![Cloister crossing](prototype/cloister.png) |

## Sources, responsibilities and exports

Owners below identify project maintenance responsibilities. All art, writing
and sounds here come from ObskurEngine project sources. No third-party
illustrations, recordings or fonts are needed. No separate redistribution
licence for these project assets was found. Keep the sources with the project
and clear rights with the rights holders before external reuse. Tiled, Ink,
Pillow and Aseprite are authoring tools. Their licences do not grant rights to
the artwork. Prebuilt assets are committed.

| Assets and owner | Source and export from repository root | Acceptance reference |
| --- | --- | --- |
| Four rooms, exits and lights · level design | Edit `games/chapel/maps/{orchard,nave,crypt,cloister}.tmj` as finite isometric Tiled JSON, preserving the external tilesets. Copy `heights`, `tops`, `cliffs` PNG and TSJ pairs from `games/courtyard/maps`. Copy `evening.json` from that project. | All five plates above, with a clear continuous road |
| Chapel, lamps, stones, heather, windows and tree · environment art | Run `python art/courtyard/draw.py --check` with Pillow. Copy `chapel`, `lantern`, `stone`, `heather`, `tracery`, `tree` and `tree@emissive` PNGs plus `ember.json` from `games/courtyard/sprites` to the matching game folder. Keep pivots and shadows in the prefabs. | Approach for gate and canopy, nave for light pool, crypt for stone spacing |
| Sedge and mount · character art | Follow the [Aseprite handoff](../actors/README.md) for `art/actors/sedge`. Prototype uses the on-foot `sedge.png` and `sedge.json` from `games/belfry/sprites`. Use the mounted export and mare for the rider pass. | [Direction and equipment sheet](../../tests/render/goldens/sedge.png), orchard |
| Rill, Scribe and planned trader · character art | Copy `games/sample/sprites/player.png` once. Differentiate roles by tint in their prefabs, then replace the stand-ins with readable silhouettes on the same ground pivot. | Orchard and nave for dialogue spacing, [dialogue UI](../../tests/render/goldens/dialogue_choices.png) |
| Bell, Warden and projectiles · combat design | Copy `games/belfry/sprites/warden.png`. Reuse the lantern image for Bell, Ember and LightShot with individual tints and lights. Keep attack warnings in the stock combat renderer. | Crypt and [M17 encounter](../courtyard/README.md#bell-warden-review) |
| Story, quest and endings · narrative design | Compile [register.ink](../../games/chapel/register.ink) using the [play guide](../../games/chapel/README.md). Save JSON records and Lua directly under `data` and `scripts`. | [Choice layout](../../tests/render/goldens/dialogue_choices.png) and both route tests |
| Text, menus, HUD and credits · UI art | Run `python assets/ui/make_font.py` and `python assets/ui/make_theme.py` for the stock pixel5x7, Latin-1 and theme PNG/JSON pairs. Use the same styles for title and credits. | [HUD](../../tests/render/goldens/rpg_hud.png), [quest tracker](../../tests/render/goldens/quest_hud.png) |
| Classic finish · environment art | Start from the courtyard sheets above. Draw clustered turf, irregular flags and two visible wall faces on the existing tile grid. Export lossless PNG at one pixel per world unit. | [Classic gate](../../tests/render/goldens/courtyard_front.png), compare a still and a moving shot at 8× |
| Painterly finish · environment and UI art | Start from `python art/courtyard/draw.py --dusk-project build/chapel-study` in a fresh folder. Use the [river study](../courtyard/river.py) for water and masonry. Separate canopy, windows, petals and mist, then layer a framed HUD over the shared route. Keep logical pivots at four art pixels per unit and a 640×360 presentation target. | [Dusk gate](../courtyard/dusk_front.png) and the same five camera positions |

## Sound list

Project audio owns the six short cues. Run `python assets/combat/make_cues.py`
to regenerate 24 kHz mono 16-bit PCM in place. No music or voice recording
is required. Keep the ground shapes and dialogue legible with audio muted.

| Listen | Trigger and intended sound |
| --- | --- |
| [Sweep](../../assets/combat/sweep.wav) | Melee, descending blade |
| [Bow](../../assets/combat/bow.wav) | Ranged launch, rising string |
| [Pulse](../../assets/combat/pulse.wav) | Area attack, low repeated pulse |
| [Impact](../../assets/combat/impact.wav) | Contact, short bright tap |
| [Hurt](../../assets/combat/hurt.wav) | Player injury, lower double beat |
| [Ring](../../assets/combat/ring.wav) | Critical accent, peaceful release or first valid return, high paired tones |

## Recheck

Run `python art/chapel/test_brief.py` for exported sprite and tile provenance
and non-silent PCM lengths. Run `ctest --test-dir build/windows-mingw-dev -R "Silent Chapel" --output-on-failure`
after building the tests. The render test drives New game, conversations,
combat and travel with key events. Its peaceful run writes the five named
plates to `obskur_render_tests/chapel-peace` under the OS temporary folder.
Review those five files before replacing references. Exclude save thumbnails.
These checks establish prototype behavior. Final art approval, listening on
hardware and the independent production trial are separate reviews.
