// Atlas pages (roadmap M1.3, ARCHITECTURE.md §9.4): GL_TEXTURE_2D_ARRAY pages, uploads with a
// 1 px extrusion, page growth that keeps earlier pages, hot-reload replacement, the CPU alpha
// bitmask, and a golden of packed images sampled back exactly into the low-resolution target.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "gfx/handle.hpp"
#include "gfx/texture.hpp"
#include "render/atlas.hpp"
#include "render/atlas_packer.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ostream> // doctest prints the captured std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace {

namespace gfx = obskur::gfx;
using obskur::DebugSprite;
using obskur::assets::Image;
using obskur::render::Atlas;
using obskur::render::AtlasRegion;
using obskur::render::extrudeImage;
using obskur::render::kAtlasPadding;
using obskur::test::makeRenderEngine;
using obskur::test::RenderEngineDesc;

constexpr glm::vec4 kDuskViolet{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kDuskViolet8{28, 23, 41, 255};

// A deterministic test image: a colour gradient keyed by seed, with a transparent notch in the
// top-right corner and a hole in the middle, and one texel of partial alpha below the 0.5 cutoff
// (transparent for binary-alpha sprites, §9.6). Every texel differs from its neighbours, so a
// one-texel shift anywhere shows up.
Image makeImage(int w, int h, int seed) {
    Image image(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const auto r = static_cast<std::uint8_t>((seed * 53 + x * 17 + y * 3) & 0xFF);
            const auto g = static_cast<std::uint8_t>((seed * 29 + y * 23 + x * 5) & 0xFF);
            const auto b = static_cast<std::uint8_t>((seed * 71 + (x ^ y) * 11) & 0xFF);
            image.set(x, y, {r, g, b, 255});
        }
    }
    for (int y = 0; y < h / 3; ++y) {
        for (int x = w - 1 - y; x < w; ++x) image.set(x, y, {0, 0, 0, 0});
    }
    if (w >= 5 && h >= 5) image.set(w / 2, h / 2, {255, 255, 255, 0});
    image.set(0, h - 1, {image.at(0, h - 1).r, 0, 0, 77});
    return image;
}

// The sub-image of a page layer at pos.
Image crop(const Image& page, glm::ivec2 pos, glm::ivec2 size) {
    Image out(size.x, size.y);
    for (int y = 0; y < size.y; ++y) {
        for (int x = 0; x < size.x; ++x) out.set(x, y, page.at(pos.x + x, pos.y + y));
    }
    return out;
}

// Checks one region of a read-back page: its padded slot holds the extruded image, and the alpha
// bitmask matches the image's alpha.
void checkRegion(const Atlas& atlas, const Image& layer, const AtlasRegion& region,
                 const Image& image) {
    REQUIRE(region.size == glm::ivec2(image.width, image.height));
    CHECK(crop(layer, region.pos, region.size) == image);
    CHECK(crop(layer, region.pos - kAtlasPadding, region.size + 2 * kAtlasPadding) ==
          extrudeImage(image));
    int mismatches = 0;
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            const bool opaque = obskur::assets::isOpaque(image.at(x, y));
            if (atlas.opaqueAt(region.page, region.pos + glm::ivec2(x, y)) != opaque) ++mismatches;
        }
    }
    CHECK(mismatches == 0);
}

std::size_t liveTextures() {
    return gfx::liveObjectCount(gfx::ObjectKind::Texture);
}

} // namespace

TEST_CASE("texture arrays upload, read back and keep their layers when resized") {
    auto engine = makeRenderEngine(kDuskViolet);
    gfx::resetDebugCounters();
    const std::size_t textures = liveTextures();
    const std::size_t framebuffers = gfx::liveObjectCount(gfx::ObjectKind::Framebuffer);
    {
        gfx::TextureArray array =
            gfx::TextureArray::create({.size = {16, 8}, .layers = 2, .label = "test array"});
        REQUIRE(array);
        CHECK(array.layers() == 2);
        CHECK(array.byteSize() == 16u * 8u * 2u * 4u);
        CHECK(gfx::TextureArray::maxLayers() >= 256); // GL 3.3 minimum

        const Image a = makeImage(16, 8, 1);
        const Image b = makeImage(16, 8, 2);
        array.upload(0, {0, 0}, {16, 8}, a.pixels.data());
        array.upload(1, {0, 0}, {16, 8}, b.pixels.data());
        CHECK(array.readLayer(0) == a);
        CHECK(array.readLayer(1) == b);

        // A sub-region lands at its texel position: row y of the upload is texel row pos.y + y.
        const Image patch = makeImage(3, 2, 9);
        array.upload(1, {5, 4}, {3, 2}, patch.pixels.data());
        const Image layer1 = array.readLayer(1);
        CHECK(crop(layer1, {5, 4}, {3, 2}) == patch);
        CHECK(layer1.at(4, 4) == b.at(4, 4));

        array.resizeLayers(5);
        CHECK(array.layers() == 5);
        CHECK(array.readLayer(0) == a);
        CHECK(array.readLayer(1) == layer1);
        array.resizeLayers(1);
        CHECK(array.layers() == 1);
        CHECK(array.readLayer(0) == a);
        CHECK(liveTextures() == textures + 1);
    }
    CHECK(liveTextures() == textures);
    CHECK(gfx::liveObjectCount(gfx::ObjectKind::Framebuffer) == framebuffers);
    CHECK(gfx::debugCounters().errors == 0);
}

TEST_CASE("the atlas uploads 2048 pages with extruded regions and an alpha bitmask") {
    auto engine = makeRenderEngine(kDuskViolet);
    gfx::resetDebugCounters();
    Atlas& atlas = engine->atlas();
    CHECK(atlas.pageSize() == 2048);
    CHECK(atlas.pageCount() == 0);
    CHECK_FALSE(atlas.texture()); // nothing is allocated before the first image

    std::vector<Image> images;
    for (int i = 0; i < 12; ++i) images.push_back(makeImage(5 + 7 * i, 40 - 3 * i, i));
    const auto regions = atlas.add(images);
    REQUIRE(regions.size() == images.size());
    CHECK(atlas.pageCount() == 1);
    CHECK(atlas.regionCount() == images.size());
    REQUIRE(atlas.texture());
    CHECK(atlas.texture().size() == glm::ivec2(2048, 2048));

    const Image layer = atlas.texture().readLayer(0);
    for (std::size_t i = 0; i < images.size(); ++i) {
        REQUIRE(regions[i].has_value());
        CAPTURE(i);
        checkRegion(atlas, layer, *regions[i], images[i]);
    }
    // Texels no region covers are transparent and not in the mask.
    CHECK(layer.at(2047, 2047) == glm::u8vec4(0, 0, 0, 0));
    CHECK_FALSE(atlas.opaqueAt(0, {2047, 2047}));
    CHECK_FALSE(atlas.opaqueAt(1, {1, 1})); // no such page

    // An image too large for a page is refused.
    CHECK_FALSE(atlas.add(Image(2047, 4, {1, 2, 3, 255})).has_value());
    CHECK(atlas.pageCount() == 1);

    const auto stats = atlas.stats();
    CHECK(stats.pages == 1);
    CHECK(stats.layers == 1);
    CHECK(stats.regions == images.size());
    CHECK(stats.bytes == 2048ull * 2048ull * 4ull);
    CHECK(stats.fill > 0.0);
    CHECK(stats.fill < 0.01);
    CHECK(gfx::debugCounters().errors == 0);
}

TEST_CASE("atlas pages grow one by one and earlier pages survive the texture array growing") {
    auto engine =
        makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet, .atlasPageSize = 64});
    gfx::resetDebugCounters();
    Atlas& atlas = engine->atlas();

    // Each 40×40 image takes most of a 64×64 page, so every add opens a page: layers grow 1, 2,
    // 4, 8 and copy the earlier layers each time.
    std::vector<Image> images;
    std::vector<AtlasRegion> regions;
    for (int i = 0; i < 6; ++i) {
        images.push_back(makeImage(40, 40, 100 + i));
        const auto r = atlas.add(images.back());
        REQUIRE(r.has_value());
        CHECK(r->page == i);
        regions.push_back(*r);
    }
    CHECK(atlas.pageCount() == 6);
    CHECK(atlas.texture().layers() == 8);
    for (std::size_t i = 0; i < images.size(); ++i) {
        CAPTURE(i);
        checkRegion(atlas, atlas.texture().readLayer(regions[i].page), regions[i], images[i]);
    }
    // Layers allocated ahead of use are transparent.
    CHECK(atlas.texture().readLayer(7).at(10, 10) == glm::u8vec4(0, 0, 0, 0));
    CHECK(gfx::debugCounters().errors == 0);
}

TEST_CASE("hot reload replaces an image in its region when it fits") {
    auto engine =
        makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet, .atlasPageSize = 128});
    Atlas& atlas = engine->atlas();
    const Image first = makeImage(20, 16, 1);
    const Image neighbour = makeImage(30, 30, 2);
    const auto region = atlas.add(first);
    const auto other = atlas.add(neighbour);
    REQUIRE(region);
    REQUIRE(other);

    // A smaller image goes into the same slot; the rest of the slot becomes transparent.
    const Image smaller = makeImage(12, 9, 3);
    const auto updated = atlas.replace(*region, smaller);
    REQUIRE(updated.has_value());
    CHECK(updated->page == region->page);
    CHECK(updated->pos == region->pos);
    CHECK(updated->size == glm::ivec2(12, 9));
    CHECK(updated->capacity == region->capacity);
    Image layer = atlas.texture().readLayer(region->page);
    checkRegion(atlas, layer, *updated, smaller);
    CHECK(layer.at(region->pos.x + 15, region->pos.y + 12) == glm::u8vec4(0, 0, 0, 0));
    CHECK_FALSE(atlas.opaqueAt(region->page, region->pos + glm::ivec2(15, 12)));
    checkRegion(atlas, layer, *other, neighbour); // the neighbour is untouched

    // Growing back to the original size still fits the slot; larger does not.
    const Image back = makeImage(20, 16, 4);
    const auto again = atlas.replace(*updated, back);
    REQUIRE(again.has_value());
    layer = atlas.texture().readLayer(region->page);
    checkRegion(atlas, layer, *again, back);
    CHECK_FALSE(atlas.replace(*again, makeImage(21, 16, 5)).has_value());
    checkRegion(atlas, layer, *other, neighbour);
}

TEST_CASE("golden: packed images sampled back exactly from several atlas pages") {
    // Small pages, so the images spread over several texture-array layers.
    auto engine =
        makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet, .atlasPageSize = 64});
    Atlas& atlas = engine->atlas();

    std::vector<Image> images;
    for (int i = 0; i < 24; ++i) {
        images.push_back(makeImage(6 + (i * 7) % 41, 5 + (i * 11) % 33, i + 1));
    }
    const auto regions = atlas.add(images);
    CHECK(atlas.pageCount() >= 3);

    // Lay the images out in rows across the 320×180 target, one pixel apart, and build the
    // expected frame on the CPU: the clear colour with every opaque texel copied over it.
    Image expected(obskur::test::kFrameWidth, obskur::test::kFrameHeight, kDuskViolet8);
    glm::ivec2 cursor{2, 2};
    int rowHeight = 0;
    for (std::size_t i = 0; i < images.size(); ++i) {
        REQUIRE(regions[i].has_value());
        const Image& image = images[i];
        if (cursor.x + image.width > expected.width - 2) {
            cursor = {2, cursor.y + rowHeight + 1};
            rowHeight = 0;
        }
        REQUIRE(cursor.y + image.height <= expected.height);
        engine->debugSprites().push_back(DebugSprite{.pos = cursor, .region = *regions[i]});
        for (int y = 0; y < image.height; ++y) {
            for (int x = 0; x < image.width; ++x) {
                const glm::u8vec4 texel = image.at(x, y);
                if (obskur::assets::isOpaque(texel))
                    expected.set(cursor.x + x, cursor.y + y, texel);
            }
        }
        cursor.x += image.width + 1;
        rowHeight = std::max(rowHeight, image.height);
    }

    gfx::resetDebugCounters();
    REQUIRE(engine->step(1));
    const Image& target = engine->lastTarget();
    const auto diff = obskur::test::compareImages(target, expected, 0);
    CHECK_MESSAGE(diff.matches(), obskur::test::describe(diff, target, expected, 0));
    CHECK(gfx::debugCounters().errors == 0);

    const auto result =
        obskur::test::checkGolden("atlas_sampled", target, 0, obskur::test::defaultGoldenConfig());
    if (result.passed && !result.message.empty()) MESSAGE(result.message); // update mode
    CHECK_MESSAGE(result.passed, result.message);
}
