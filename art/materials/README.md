# Material preview

[Watch the light turn over wet slate, folded cloth and polished bronze](turn.mp4).
All three use the same curved form. Watch the broad, uneven patch of light
on the cracked slate, the soft bands on the cloth and the small bright
reflection on the bronze. The gold registration mark stays lit.

## Try it locally

From the repository root, build the cook tool with the preset for your platform.

```sh
cmake --build --preset linux-gcc-dev --target obskur_cook
build/linux-gcc-dev/bin/obskur_cook material art/materials/study.json 0 build/study
```

Open `build/study/index.html` locally. Keep the adjacent PNGs together.
Pause or drag the slider to compare the same light angle on every surface.
Reduced-motion preferences start the viewer paused. The strip `turn.png`
contains 16 azimuths at a fixed 45° elevation. The numbered PNGs below
the viewer show the selected frame of each supplied channel.

For your own sheet, run `obskur_cook aseprite hero.aseprite` and then
`obskur_cook material hero.json 2 build/hero-study` for the third frame.
Use an unused directory for every export. The preview reads the existing
JSON and PNGs without requiring Aseprite. If you delete a layer in Aseprite,
check for a stale sibling PNG before previewing again.

## Authoring

Use untrimmed, unrotated frames. Keep the same dimensions and layout across
the entire strip. A mismatch reports the channel and first frame outside
its bounds, or the selected frame when only the sheet dimensions differ.
Frame numbering starts at zero. Preview a frame up to 1024×1024. This limit
bounds the CPU preview strip independently of the runtime atlas.

| Layer | Interpretation | Missing or transparent |
|---|---|---|
| Albedo | Merged colour, alpha below 128 discards the pixel | Required |
| `@normal` | RGB tangent normal, positive X right and Y up | Face the viewer |
| `@emissive` | RGB additive colour | Black |
| `@depth` | Red channel equals 128 plus depth offset | Zero offset |
| `@occlusion` | Red scales ambient fill, black blocks it | White |
| `@roughness` | Red broadens the highlight as it rises | White |
| `@specular` | Red controls reflection strength | Black |

Name siblings after the image, e.g. `hero@roughness.png`. Alpha below 128
on an optional layer uses its default. Black normal texels also use the
front-facing fallback. Depth is visible for inspection and affects ordering
in the game. It does not displace the preview surface.

The preview uses a diffuse term, ambient fill and a Blinn–Phong highlight
with an approximate gamma of two. It omits scene lighting, tone mapping and
shadows. The three new masks only affect this offline study. The runtime
keeps its existing atlas format, analytic normal fallback and shaders.
The new layer names are reserved by the exporter. Rename any colour layer
that previously used one of those names before re-exporting.

## Reproduce the sample

`python3 art/materials/swatches.py` regenerates the source PNGs and JSON
with Pillow. After running the preview command above, encode the review
movie with FFmpeg using the same sixteen frames three times.

```sh
ffmpeg -loop 1 -framerate 6 -i build/study/turn.png \
  -vf 'crop=144:48:144*mod(n\,16):0,scale=864:288:flags=neighbor' \
  -frames:v 48 -c:v libx264 -crf 10 -pix_fmt yuv420p -movflags +faststart turn.mp4
```
