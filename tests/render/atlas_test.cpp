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
#include "sim/anim/sprite_sheet.hpp"
#include "sim/scene/scene.hpp"
#include <filesystem>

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
    const auto& memory = gfx::textureMemory();
    const auto initial = memory.current;
    gfx::resetTexturePeak();
    const std::size_t textures = liveTextures();
    const std::size_t framebuffers = gfx::liveObjectCount(gfx::ObjectKind::Framebuffer);
    {
        gfx::TextureArray array = gfx::TextureArray::create({.size = {16, 8},
                                                             .layers = 2,
                                                             .label = "test array",
                                                             .group = gfx::TextureGroup::Atlas});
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

        CHECK(memory.current == initial + array.byteSize());
        array.resizeLayers(5);
        CHECK(memory.peak == initial + 7u * 16u * 8u * 4u);
        CHECK(memory.current == initial + array.byteSize());
        CHECK(memory.live.at(array.id()).group == gfx::TextureGroup::Atlas);
        CHECK(memory.live.at(array.id()).extent == glm::ivec3(16, 8, 5));
        gfx::resetTexturePeak();
        array.resizeLayers(5);
        CHECK(memory.peak == memory.current);
        CHECK(array.layers() == 5);
        CHECK(array.readLayer(0) == a);
        CHECK(array.readLayer(1) == layer1);
        array.resizeLayers(0);
        CHECK(memory.current == initial + 16u * 8u * 4u);
        CHECK(memory.peak == initial + 6u * 16u * 8u * 4u);
        CHECK(array.layers() == 1);
        CHECK(array.readLayer(0) == a);
        CHECK(liveTextures() == textures + 1);
    }
    CHECK(memory.current == initial);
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

TEST_CASE("oversized atlas sheet imports from disk and reloads without page or channel drift") {
    using obskur::anim::SpriteSheet;
    const auto dir = std::filesystem::temp_directory_path() / "obskur_tests" / "split_reload";
    std::filesystem::create_directories(dir);
    const std::string json = R"({"frames":[
      {"frame":{"x":0,"y":0,"w":12,"h":12},"duration":50},
      {"frame":{"x":12,"y":0,"w":12,"h":12},"duration":50},
      {"frame":{"x":12,"y":0,"w":12,"h":12},"duration":50}],
      "meta":{"image":"strip.png"}})";
    obskur::assets::writeFile({reinterpret_cast<const std::uint8_t*>(json.data()), json.size()},
                              dir / "strip.json");
    auto engine = makeRenderEngine(RenderEngineDesc{.atlasPageSize = 16});
    auto& atlas = engine->atlas();
    auto& assets = engine->assets();
    REQUIRE(assets.vfs().mount(dir));
    auto save = [&](int n) {
        Image image(24, 12);
        for (int x = 0; x < 24; ++x)
            for (int y = 0; y < 12; ++y)
                image.set(
                    x, y,
                    {static_cast<std::uint8_t>(x + n), static_cast<std::uint8_t>(y), 99, 255});
        for (const auto* path :
             {"strip.png", "strip@normal.png", "strip@emissive.png", "strip@depth.png"})
            REQUIRE(obskur::assets::savePng(image, dir / path));
    };
    save(0);
    auto handle = assets.loadNow<SpriteSheet>("strip.json");
    REQUIRE(handle.ready());
    REQUIRE(atlas.sheets().contains(handle.id()));
    const auto slots = atlas.sheets().at(handle.id());
    REQUIRE(slots.size() == 2);
    const auto baseline = atlas.stats();
    const auto& memory = gfx::textureMemory();
    gfx::resetTexturePeak();
    const auto beforeReload = memory.current;
    CHECK(memory.byGroup[static_cast<std::size_t>(gfx::TextureGroup::Atlas)] ==
          baseline.bytes + baseline.channelBytes);
    REQUIRE(baseline.pages == 2);
    CHECK(baseline.channelBytes == baseline.bytes * 2);
    for (int n = 0; n <= 10; ++n) {
        if (n > 0) {
            save(n);
            REQUIRE(assets.reload(handle.id()));
            assets.waitAll();
        }
        REQUIRE(atlas.sheets().at(handle.id()) == slots);
        CHECK(memory.current == beforeReload);
        CHECK(memory.peak == beforeReload);
        CHECK(atlas.stats().bytes == baseline.bytes);
        CHECK(atlas.stats().channelBytes == baseline.channelBytes);
        CHECK(atlas.regionCount() == baseline.regions);
        for (const auto& [rect, slot] : slots) {
            const auto color = atlas.texture().readLayer(slot.page);
            const auto mat = atlas.materialTexture().readLayer(slot.page);
            const auto glow = atlas.emissiveTexture().readLayer(slot.page);
            for (int y = -1; y <= 12; ++y)
                for (int x = -1; x <= 12; ++x) {
                    const int u = slot.pos.x + x, v = slot.pos.y + y;
                    const auto r = static_cast<std::uint8_t>(rect[0] + std::clamp(x, 0, 11) + n);
                    const auto g = static_cast<std::uint8_t>(std::clamp(y, 0, 11));
                    REQUIRE(color.at(u, v) == glm::u8vec4(r, g, 99, 255));
                    REQUIRE(mat.at(u, v) == glm::u8vec4(r, g, 99, r));
                    REQUIRE(glow.at(u, v) == glm::u8vec4(r, g, 99, 0));
                }
        }
    }
    auto& scene = engine->scene();
    const auto actor = scene.spawn({40, 20, 0});
    auto& sprite = scene.registry().emplace<obskur::scene::Sprite>(actor);
    sprite.image = handle.id();
    sprite.srcSize = {12, 12};
    sprite.srcPos = {12, 0};
    REQUIRE(engine->step(1));
    CHECK(engine->pickEntity({21, 31}) == actor);
    CHECK_FALSE(engine->pickEntity({32, 31}));
    for (const auto* path : {"strip@normal.png", "strip@emissive.png", "strip@depth.png"})
        REQUIRE(std::filesystem::remove(dir / path));
    REQUIRE(obskur::assets::savePng(Image(24, 12), dir / "strip.png"));
    REQUIRE(assets.reload(handle.id()));
    assets.waitAll();
    REQUIRE(engine->step(1));
    CHECK_FALSE(engine->pickEntity({21, 31}));
    for (const auto& item : slots) {
        const auto& slot = item.second;
        CHECK_FALSE(atlas.opaqueAt(slot.page, slot.pos));
        CHECK(atlas.materialTexture().readLayer(slot.page).at(slot.pos.x, slot.pos.y) ==
              obskur::render::kNeutralMaterial);
        CHECK(atlas.emissiveTexture().readLayer(slot.page).at(slot.pos.x, slot.pos.y) ==
              glm::u8vec4(0));
    }
    // A reload back to one ordinary region must retire the split lookup.
    const std::string single =
        R"({"frames":[{"frame":{"x":0,"y":0,"w":12,"h":12},"duration":50}],"meta":{"image":"strip.png"}})";
    obskur::assets::writeFile({reinterpret_cast<const std::uint8_t*>(single.data()), single.size()},
                              dir / "strip.json");
    REQUIRE(obskur::assets::savePng(Image(12, 12, {30, 40, 50, 255}), dir / "strip.png"));
    REQUIRE(assets.reload(handle.id()));
    assets.waitAll();
    CHECK_FALSE(atlas.sheets().contains(handle.id()));
    sprite.srcPos = {};
    REQUIRE(engine->step(1));
    CHECK(engine->pickEntity({21, 31}) == actor);
    CHECK(gfx::debugCounters().errors == 0);
}

TEST_CASE("oversized atlas sheet rejects unsupported frames before mutating live slots") {
    auto engine = makeRenderEngine(RenderEngineDesc{.atlasPageSize = 16});
    auto& atlas = engine->atlas();
    obskur::anim::SpriteSheet sheet;
    sheet.albedo = Image(32, 16, {30, 40, 50, 255});
    std::string error;
    CHECK_FALSE(atlas.splitSheet(1, sheet, error));
    CHECK_FALSE(error.empty());
    sheet.frames.emplace_back().size = {14, 14};
    REQUIRE(atlas.splitSheet(1, sheet, error));
    const auto before = atlas.sheets();
    sheet.albedo = Image(32, 16);
    auto& invalid = sheet.frames.emplace_back();
    invalid.size = {15, 4};
    CHECK_FALSE(atlas.splitSheet(1, sheet, error));
    CHECK(error.find("frame 1") != std::string::npos);
    CHECK(error.find("14x14") != std::string::npos);
    invalid.size = {4, 4};
    invalid.pos = {INT32_MAX, 0};
    CHECK_FALSE(atlas.splitSheet(1, sheet, error));
    invalid.pos = {14, 0};
    sheet.normal = Image(16, 16);
    CHECK_FALSE(atlas.splitSheet(1, sheet, error));
    CHECK(atlas.stats().rejectedFrames == 4);
    CHECK(atlas.sheets() == before);
    CHECK(atlas.regionCount() == 1);
    CHECK(atlas.opaqueAt(0, before.at(1).begin()->second.pos));
    atlas.forgetSheet(1);
    CHECK(atlas.sheets().empty());
}

TEST_CASE("oversized atlas eight directions with equipment and matching channels on 2048 pages") {
    auto engine = makeRenderEngine(RenderEngineDesc{.atlasPageSize = 2048});
    auto& atlas = engine->atlas();
    obskur::anim::SpriteSheet sheet;
    constexpr int width = 16 * 192, height = 4 * 192;
    sheet.albedo = Image(width, height, {42, 41, 40, 255});
    sheet.normal = Image(width, height, {70, 80, 90, 255});
    sheet.depth = Image(width, height, {130, 0, 0, 255});
    sheet.emissive = Image(width, height, {60, 20, 10, 255});
    for (int direction = 0; direction < 8; ++direction) {
        const auto dir = static_cast<obskur::anim::Direction>(direction);
        auto& clip = sheet.clips.emplace_back();
        clip.base = "walk";
        clip.name = "walk_" + std::string(obskur::anim::directionSuffix(dir));
        clip.direction = dir;
        clip.from = direction * 8;
        clip.to = clip.from + 7;
        for (int pose = 0; pose < 8; ++pose) {
            const int i = direction * 8 + pose;
            clip.sequence.push_back(i);
            auto& frame = sheet.frames.emplace_back();
            frame.pos = {i % 16 * 192, i / 16 * 192};
            frame.size = {192, 192};
        }
        REQUIRE(sheet.findClip("walk", dir).clip == direction);
    }
    std::string error;
    REQUIRE(atlas.splitSheet(7, sheet, error));
    sheet.albedo = Image(width, height, {60, 70, 80, 255});
    REQUIRE(atlas.splitSheet(8, sheet, error));
    const auto stats = atlas.stats();
    const auto slots = atlas.sheets().at(8);
    for (int reload = 0; reload < 3; ++reload) {
        sheet.albedo.set(0, 0, {static_cast<std::uint8_t>(reload), 0, 0, 255});
        REQUIRE(atlas.splitSheet(8, sheet, error));
        CHECK(atlas.sheets().at(8) == slots);
        CHECK(atlas.regionCount() == stats.regions);
        CHECK(atlas.pageCount() == stats.pages);
        CHECK(atlas.stats().bytes == stats.bytes);
        CHECK(atlas.stats().channelBytes == stats.channelBytes);
    }
    REQUIRE(stats.usage.size() == 2);
    REQUIRE(stats.regions == 128);
    CHECK(stats.rejectedFrames == 0);
    CHECK(stats.bytes == 32ull * 1024 * 1024);
    CHECK(stats.channelBytes == 64ull * 1024 * 1024);
    CHECK(stats.usage[0].regions == 100);
    CHECK(stats.usage[1].regions == 28);
    for (auto page : stats.usage) {
        CHECK(page.reserved == page.regions * 194u * 194u);
        CHECK(page.padding == page.regions * (194u * 194u - 192u * 192u));
    }
    for (const auto& f : sheet.frames) {
        const auto body = obskur::render::spriteFrame({}, &atlas.sheets(), 7, f.pos, f.size);
        const auto equipment = obskur::render::spriteFrame({}, &atlas.sheets(), 8, f.pos, f.size);
        CHECK(body.size == f.size);
        CHECK(equipment.size == f.size);
        CHECK(body != equipment);
    }
    CHECK(gfx::debugCounters().errors == 0);
}

TEST_CASE("atlas recycles retired sprite capacity without stale channels or aliases") {
    auto engine = makeRenderEngine(RenderEngineDesc{.atlasPageSize = 16});
    auto& atlas = engine->atlas();
    auto& assets = engine->assets();
    auto hero = assets.add("hero.png", Image(14, 14, {12, 18, 24, 255}));
    const auto slot = engine->spriteImages().at(hero.id());
    REQUIRE(atlas.setMaterial(slot, Image(14, 14, {128, 64, 200, 40})));
    REQUIRE(atlas.setEmissive(slot, Image(14, 14, {12, 90, 20, 255})));
    const auto slots = atlas.regionCount();
    hero.reset();
    const auto fresh = atlas.add(Image(14, 14));
    REQUIRE(fresh.has_value());
    CHECK(*fresh == slot);
    CHECK(atlas.regionCount() == slots);
    CHECK_FALSE(atlas.opaqueAt(slot.page, slot.pos));
    CHECK(atlas.texture().readLayer(slot.page).at(slot.pos.x, slot.pos.y) == glm::u8vec4(0));
    CHECK(atlas.materialTexture().readLayer(slot.page).at(0, 0) ==
          obskur::render::kNeutralMaterial);
    CHECK(atlas.emissiveTexture().readLayer(slot.page).at(15, 15) == glm::u8vec4(0));
    auto other = assets.add("other.png", Image(14, 14, {1, 2, 3, 255}));
    CHECK(engine->spriteImages().at(other.id()) != *fresh);
    CHECK(atlas.regionCount() == slots + 1);
}

TEST_CASE("atlas recycles removed split frames and keeps shared rectangles live") {
    auto engine = makeRenderEngine(RenderEngineDesc{.atlasPageSize = 16});
    auto& atlas = engine->atlas();
    obskur::anim::SpriteSheet sheet;
    sheet.albedo = Image(28, 14, {1, 2, 3, 255});
    sheet.frames.emplace_back().size = {14, 14};
    auto& second = sheet.frames.emplace_back();
    second.pos = {14, 0};
    second.size = {14, 14};
    std::string error;
    REQUIRE(atlas.splitSheet(5, sheet, error));
    const auto slots = atlas.sheets().at(5);
    REQUIRE(slots.size() == 2);
    sheet.frames.pop_back();
    REQUIRE(atlas.splitSheet(5, sheet, error));
    REQUIRE(atlas.sheets().at(5).size() == 1);
    CHECK(atlas.sheets().at(5).begin()->second == slots.begin()->second);
    const auto other = atlas.add(Image(14, 14));
    REQUIRE(other.has_value());
    CHECK(*other == slots.rbegin()->second);
    atlas.forgetSheet(5);
    REQUIRE(atlas.splitSheet(6, sheet, error));
    CHECK(atlas.sheets().at(6).begin()->second == slots.begin()->second);
    CHECK(atlas.regionCount() == 2);
}

TEST_CASE("atlas reuse matches the original capacity after a shrink and consumes each slot once") {
    auto engine = makeRenderEngine(RenderEngineDesc{.atlasPageSize = 32});
    auto& atlas = engine->atlas();
    const auto first = atlas.add(makeImage(14, 12, 1));
    auto second = atlas.add(makeImage(14, 12, 2));
    REQUIRE(first);
    REQUIRE(second);
    const auto other = *second;
    auto shrunk = atlas.replace(*first, makeImage(8, 6, 3));
    REQUIRE(shrunk);
    atlas.release(*shrunk);
    CHECK(*shrunk == AtlasRegion{});
    atlas.release(*shrunk);
    atlas.release(*second);
    const auto small = atlas.add(makeImage(8, 6, 4));
    REQUIRE(small);
    CHECK(atlas.regionCount() == 3);
    const auto a = atlas.add(makeImage(14, 12, 5));
    const auto b = atlas.add(makeImage(14, 12, 6));
    REQUIRE(a);
    REQUIRE(b);
    CHECK(*a != *b);
    CHECK((*a == *first || *a == other));
    CHECK((*b == *first || *b == other));
    CHECK(atlas.regionCount() == 3);
    REQUIRE(atlas.add(makeImage(14, 12, 7)));
    CHECK(atlas.regionCount() == 4);
    checkRegion(atlas, atlas.texture().readLayer(a->page), *a, makeImage(14, 12, 5));
    checkRegion(atlas, atlas.texture().readLayer(b->page), *b, makeImage(14, 12, 6));
}
