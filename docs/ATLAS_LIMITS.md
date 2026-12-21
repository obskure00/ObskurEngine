# Sprite sheet limits and atlas diagnostics

A 2048×2048 page holds a maximum **2046×2046** image or animation frame.
The remaining texels repeat the outermost row and column on each edge, including
the corners. With a custom page size P, each frame dimension must be in
1…P−2. A 2047×1 strip needs a frame table or a different export.

## Authoring a large animation

1. Export Aseprite JSON and its albedo PNG. Keep all frames within the image.
   A sheet that fits uploads as one region. For larger sheets, the runtime packs
   each distinct frame rectangle separately. Duplicate rectangles share a slot.
2. Export optional `@normal`, `@depth` and `@emissive` PNGs at the same dimensions
   and layout as albedo. The decoder logs and ignores a mismatched optional file.
   Each accepted channel uses the albedo frame's page, UVs and edge extrusion.
3. Give large equipment layers their own JSON sheets with the same frame
   rectangles as the body. Each layer can occupy a different atlas page.
   Animation timing, pivots and slices remain in the original source coordinates.
   A missing rectangle skips that layer. An unframed PNG has no split points.
4. Use the F1 Render panel to inspect atlas pages, slot counts, reserved area,
   padding texels, albedo bytes, additional channel bytes and rejected frames.
   The rejection counter is cumulative for the atlas lifetime. The console
   identifies the first unsupported frame by zero-based index and gives its
   rectangle and allowed dimensions. Fix the export and reload the sheet.

An unsupported frame stops the split before any existing slot is overwritten.
A successful reload with the same rectangles replaces each slot in place,
updates its picking mask and clears removed channels. The F1 region count and page
usage measure reserved capacity, including slots available for reuse. After
a map change, sprite unload or frame removal, the next individual image
with the same width and height can take that slot. The match uses the
original allocation even if a hot reload shrank the visible image.
The upload replaces the padding and picking mask and resets any existing
material and emissive channels. Live sprites keep their UVs.

Array layers stay allocated until shutdown. Different image sizes can still
increase the high-water mark. Bulk packing starts new reservations.
A decoded sheet can still fail GPU
placement. Standalone images, particle strips and backdrops need to fit as
single regions.

## Reproducible measurement

Run the [atlas render tests](../tests/render/atlas_test.cpp) from the repository root
after building the development preset.

```sh
build/linux-gcc-dev/bin/obskur_render_tests -tc='oversized atlas*'
```

The synthetic fixture uses eight walk directions with eight poses each for
both body and equipment. Each 3072×768 source holds 64 frames of 192×192
texels. Albedo, normal, depth and emissive are present. Each packed frame
reserves 194×194 texels. The test checks the following counts on a fresh atlas.

| Page | Frames | Image texels | Padding texels | Reserved share |
|---|---:|---:|---:|---:|
| 0 | 100 | 3,686,400 | 77,200 | 89.73% |
| 1 | 28 | 1,032,192 | 21,616 | 25.12% |

The two pages allocate 32 MiB each for the albedo, combined normal/depth and
emissive arrays, or **96 MiB total** with zero rejected frames. The test
checks three equipment reloads against these allocations and the original
slot map. A separate two-page file-backed fixture uses 16×16 pages to check
every texel and padding corner across ten reloads and a final removal of
all optional channels. These figures cover allocated RGBA8 texture storage.
CPU images, alpha masks, temporary conversion buffers and driver overhead
are additional costs.
