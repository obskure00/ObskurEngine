// Atlas page packing (roadmap M1.3, ARCHITECTURE.md §9.4): skyline packing with 1 px padding,
// page overflow, size limits, determinism, edge extrusion and the per-page alpha bitmask, all
// headless.

#include "render/atlas_packer.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <random>
#include <vector>

namespace {

using obskur::assets::Image;
using obskur::render::AlphaMask;
using obskur::render::AtlasPacker;
using obskur::render::AtlasRegion;
using obskur::render::extrudeImage;
using obskur::render::kAtlasPadding;
using obskur::render::kAtlasPageSize;

// The region's slot: the region plus its padding on every side.
struct Slot {
    int page;
    glm::ivec2 min;
    glm::ivec2 max; // exclusive
};

Slot slotOf(const AtlasRegion& r) {
    return {r.page, r.pos - kAtlasPadding, r.pos + r.size + kAtlasPadding};
}

bool overlaps(const Slot& a, const Slot& b) {
    return a.page == b.page && a.min.x < b.max.x && b.min.x < a.max.x && a.min.y < b.max.y &&
           b.min.y < a.max.y;
}

// Every slot lies inside its page and no two slots overlap.
void checkLayout(const std::vector<std::optional<AtlasRegion>>& regions, int pageSize) {
    std::vector<Slot> slots;
    for (const auto& r : regions) {
        REQUIRE(r.has_value());
        const Slot s = slotOf(*r);
        CHECK(s.min.x >= 0);
        CHECK(s.min.y >= 0);
        CHECK(s.max.x <= pageSize);
        CHECK(s.max.y <= pageSize);
        slots.push_back(s);
    }
    for (std::size_t i = 0; i < slots.size(); ++i) {
        for (std::size_t j = i + 1; j < slots.size(); ++j) {
            CHECK_MESSAGE(!overlaps(slots[i], slots[j]), "slots " << i << " and " << j);
        }
    }
}

std::vector<glm::ivec2> randomSizes(std::uint32_t seed, int count, int lo, int hi) {
    std::mt19937 rng(seed);
    std::vector<glm::ivec2> sizes;
    for (int i = 0; i < count; ++i) {
        // Not std::uniform_int_distribution: its output differs between standard libraries.
        const auto pick = [&] {
            return lo + static_cast<int>(rng() % static_cast<unsigned>(hi - lo + 1));
        };
        const int w = pick();
        sizes.emplace_back(w, pick());
    }
    return sizes;
}

} // namespace

TEST_CASE("atlas pages are 2048 texels with 1 texel of padding") {
    CHECK(kAtlasPageSize == 2048);
    CHECK(kAtlasPadding == 1);
    AtlasPacker packer;
    CHECK(packer.pageSize() == 2048);
    CHECK(packer.maxImageSize() == 2046);
    CHECK(packer.pageCount() == 0);
}

TEST_CASE("the first region sits inside its padding at the page's corner") {
    AtlasPacker packer;
    const auto r = packer.pack({16, 24});
    REQUIRE(r.has_value());
    CHECK(r->page == 0);
    CHECK(r->pos == glm::ivec2(1, 1));
    CHECK(r->size == glm::ivec2(16, 24));
    CHECK(r->capacity == r->size);
    CHECK(packer.pageCount() == 1);
    CHECK(packer.usedArea(0) == 18u * 26u);
    CHECK(r->contains({1, 1}));
    CHECK(r->contains({16, 24}));
    CHECK_FALSE(r->contains({0, 1}));
    CHECK_FALSE(r->contains({17, 24}));
}

TEST_CASE("regions packed one at a time keep a padding texel apart") {
    AtlasPacker packer(64);
    std::vector<std::optional<AtlasRegion>> regions;
    for (int i = 0; i < 12; ++i) regions.push_back(packer.pack({10, 10}));
    checkLayout(regions, 64);
    // A 64×64 page holds 5 × 5 padded 12×12 slots, so 12 images need one page.
    CHECK(packer.pageCount() == 1);
    // Two neighbours along a row are exactly two padding texels apart.
    CHECK(regions[1]->pos.x - (regions[0]->pos.x + regions[0]->size.x) == 2 * kAtlasPadding);
}

TEST_CASE("a full page opens the next page, and later small images fill earlier pages first") {
    AtlasPacker packer(32);
    // A 30×30 image fills a 32×32 page with its padding.
    const auto a = packer.pack({30, 30});
    const auto b = packer.pack({30, 30});
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    CHECK(a->page == 0);
    CHECK(b->page == 1);
    CHECK(packer.pageCount() == 2);

    AtlasPacker partial(32);
    const auto big = partial.pack({30, 14}); // the top half of page 0
    const auto spill = partial.pack({30, 30}); // page 1
    const auto small = partial.pack({8, 8}); // still fits page 0
    REQUIRE(big);
    REQUIRE(spill);
    REQUIRE(small);
    CHECK(spill->page == 1);
    CHECK(small->page == 0);
}

TEST_CASE("empty and oversized images are refused without opening a page") {
    AtlasPacker packer(64);
    CHECK_FALSE(packer.pack({0, 4}).has_value());
    CHECK_FALSE(packer.pack({4, 0}).has_value());
    CHECK_FALSE(packer.pack({-1, 4}).has_value());
    CHECK_FALSE(packer.pack({63, 4}).has_value());
    CHECK_FALSE(packer.pack({4, 63}).has_value());
    CHECK(packer.pageCount() == 0);

    const auto exact = packer.pack({62, 62}); // the largest image: the page minus its padding
    REQUIRE(exact.has_value());
    CHECK(exact->pos == glm::ivec2(1, 1));

    AtlasPacker full;
    CHECK(full.pack({2046, 2046}).has_value());
    CHECK_FALSE(full.pack({2047, 1}).has_value());
}

TEST_CASE("batch packing places every image without overlap and is deterministic") {
    const std::vector<glm::ivec2> sizes = randomSizes(1234, 600, 4, 96);
    AtlasPacker a;
    const auto regions = a.pack(sizes);
    REQUIRE(regions.size() == sizes.size());
    checkLayout(regions, kAtlasPageSize);
    for (std::size_t i = 0; i < sizes.size(); ++i) CHECK(regions[i]->size == sizes[i]);
    // About 1.6 M texels of 4.2 M: one page.
    CHECK(a.pageCount() == 1);

    AtlasPacker b;
    CHECK(b.pack(sizes) == regions);

    // Equal sizes must not depend on the C library's sort order: identical requests are placed
    // in input order on every platform.
    const std::vector<glm::ivec2> same(40, glm::ivec2(20, 20));
    AtlasPacker c(256);
    const auto sameRegions = c.pack(same);
    checkLayout(sameRegions, 256);
    for (std::size_t i = 1; i < sameRegions.size(); ++i) {
        const auto& prev = *sameRegions[i - 1];
        const auto& cur = *sameRegions[i];
        const bool later =
            cur.page > prev.page || (cur.page == prev.page && cur.pos.y > prev.pos.y) ||
            (cur.page == prev.page && cur.pos.y == prev.pos.y && cur.pos.x > prev.pos.x);
        CHECK_MESSAGE(later, "region " << i << " comes before region " << i - 1);
    }
}

TEST_CASE("batch packing spills over several pages and reports unpackable entries in place") {
    std::vector<glm::ivec2> sizes = randomSizes(99, 120, 8, 40);
    sizes.insert(sizes.begin() + 7, glm::ivec2(0, 0));
    sizes.insert(sizes.begin() + 50, glm::ivec2(500, 4));
    AtlasPacker packer(128);
    const auto regions = packer.pack(sizes);
    REQUIRE(regions.size() == sizes.size());
    CHECK_FALSE(regions[7].has_value());
    CHECK_FALSE(regions[50].has_value());

    std::vector<std::optional<AtlasRegion>> packed;
    std::uint64_t area = 0;
    for (std::size_t i = 0; i < regions.size(); ++i) {
        if (i == 7 || i == 50) continue;
        REQUIRE(regions[i].has_value());
        CHECK(regions[i]->size == sizes[i]);
        packed.push_back(regions[i]);
        area +=
            static_cast<std::uint64_t>(sizes[i].x + 2) * static_cast<std::uint64_t>(sizes[i].y + 2);
    }
    checkLayout(packed, 128);
    CHECK(packer.pageCount() > 1);
    std::uint64_t used = 0;
    for (int p = 0; p < packer.pageCount(); ++p) used += packer.usedArea(p);
    CHECK(used == area);
    // The skyline packer keeps pages reasonably full: at most one page more than a perfect fit.
    const std::uint64_t perfect = (area + 128 * 128 - 1) / (128 * 128);
    CHECK(static_cast<std::uint64_t>(packer.pageCount()) <= perfect + 1);
}

TEST_CASE("extrusion repeats the edge texels, corners included") {
    Image image(3, 2);
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 3; ++x) {
            image.set(x, y,
                      {static_cast<std::uint8_t>(10 * x + 1), static_cast<std::uint8_t>(10 * y + 1),
                       7, 255});
        }
    }
    const Image out = extrudeImage(image);
    REQUIRE(out.width == 5);
    REQUIRE(out.height == 4);
    // Interior: the image itself.
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 3; ++x) CHECK(out.at(x + 1, y + 1) == image.at(x, y));
    }
    // Edges and corners.
    for (int x = 0; x < 5; ++x) {
        const int sx = x == 0 ? 0 : (x == 4 ? 2 : x - 1);
        CHECK(out.at(x, 0) == image.at(sx, 0));
        CHECK(out.at(x, 3) == image.at(sx, 1));
    }
    for (int y = 0; y < 4; ++y) {
        const int sy = y == 0 ? 0 : (y == 3 ? 1 : y - 1);
        CHECK(out.at(0, y) == image.at(0, sy));
        CHECK(out.at(4, y) == image.at(2, sy));
    }
    CHECK(extrudeImage(image, 0) == image);
    CHECK(extrudeImage(Image{}).empty());
}

TEST_CASE("atlas rows preserve clipped neighbours and repeat edges across wide padding") {
    Image source(140, 3);
    for (int y = 0; y < source.height; ++y) {
        for (int x = 0; x < source.width; ++x) {
            source.set(x, y, glm::u8vec4(x, y, 50, 127 + ((x + y) % 2)));
        }
    }
    const Image padded = extrudeImage(source, 3);
    for (int y = 0; y < padded.height; ++y) {
        for (int x = 0; x < padded.width; ++x) {
            CHECK(padded.at(x, y) == source.at(std::clamp(x - 3, 0, source.width - 1),
                                               std::clamp(y - 3, 0, source.height - 1)));
        }
    }
    for (const int dx : {-140, -67, -1, 0, 1, 63, 64, 128, 130}) {
        AlphaMask mask({130, 4});
        mask.write({0, 0}, Image(130, 4, {0, 0, 0, 255}));
        mask.write({dx, -1}, source);
        for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 130; ++x) {
                const bool outside = y >= 2 || x < dx || x - dx >= source.width;
                const bool opaque = outside || source.at(x - dx, y + 1).a >= 128;
                CHECK(mask.test({x, y}) == opaque);
            }
        }
    }
}

TEST_CASE("the alpha bitmask records which texels are opaque") {
    AlphaMask mask({130, 3}); // more than two 64-bit words per row
    CHECK(mask.size() == glm::ivec2(130, 3));
    CHECK(mask.count() == 0);

    mask.set({0, 0}, true);
    mask.set({63, 1}, true);
    mask.set({64, 1}, true);
    mask.set({129, 2}, true);
    CHECK(mask.test({0, 0}));
    CHECK(mask.test({63, 1}));
    CHECK(mask.test({64, 1}));
    CHECK(mask.test({129, 2}));
    CHECK_FALSE(mask.test({1, 0}));
    CHECK_FALSE(mask.test({0, 1}));
    CHECK(mask.count() == 4);

    // Outside the mask: always transparent, and writes are ignored.
    mask.set({130, 0}, true);
    mask.set({-1, 0}, true);
    mask.set({0, 3}, true);
    CHECK_FALSE(mask.test({130, 0}));
    CHECK_FALSE(mask.test({-1, 0}));
    CHECK(mask.count() == 4);

    mask.set({63, 1}, false);
    CHECK_FALSE(mask.test({63, 1}));
    CHECK(mask.test({64, 1}));

    // write() takes alpha ≥ 0.5 (128) as opaque (§9.6); clear() empties a rectangle.
    Image image(70, 2);
    image.set(0, 0, {0, 0, 0, 128});
    image.set(1, 0, {0, 0, 0, 127}); // just below the cutoff: transparent
    image.set(69, 1, {255, 255, 255, 255});
    image.set(5, 1, {255, 0, 0, 0}); // colour without alpha stays transparent
    AlphaMask m({200, 10});
    m.write({60, 4}, image);
    CHECK(m.count() == 2);
    CHECK(m.test({60, 4}));
    CHECK(m.test({129, 5}));
    CHECK_FALSE(m.test({65, 5}));
    m.clear({60, 4}, {70, 1});
    CHECK_FALSE(m.test({60, 4}));
    CHECK(m.test({129, 5}));
    CHECK(m.count() == 1);
}

TEST_CASE("atlas accounts for reserved area and extrusion per page") {
    AtlasPacker packer;
    REQUIRE(packer.pack({2046, 2046}));
    CHECK_FALSE(packer.pack({2047, 1}));
    REQUIRE(packer.pack({1, 1}));
    REQUIRE(packer.pack({3, 2}));
    CHECK(packer.pageCount() == 2);
    CHECK(packer.usage(0).regions == 1);
    CHECK(packer.usage(0).reserved == 2048u * 2048u);
    CHECK(packer.usage(0).padding == 2048u * 2048u - 2046u * 2046u);
    CHECK(packer.usage(1).regions == 2);
    CHECK(packer.usage(1).reserved == 29);
    CHECK(packer.usage(1).padding == 22);
    CHECK(packer.usage(-1).regions == 0);
    CHECK(packer.usage(2).regions == 0);
}

TEST_CASE("sprite frame lookup clips ordinary images and requires exact split rectangles") {
    using obskur::render::spriteFrame;
    const std::vector<AtlasRegion> images{
        {.pos = {10, 20}, .size = {12, 14}, .capacity = {12, 14}}};
    CHECK(spriteFrame(images, nullptr, 0, {}, {}) == images.front());
    CHECK(spriteFrame(images, nullptr, 1, {}, {}).size.x == 0);
    CHECK(spriteFrame(images, nullptr, 0, {-2, -3}, {8, 8}).size == glm::ivec2(6, 5));
    CHECK(spriteFrame(images, nullptr, 0, {9, 10}, {INT32_MAX, INT32_MAX}).size ==
          glm::ivec2(3, 4));
    CHECK(spriteFrame(images, nullptr, 0, {INT32_MAX, 0}, {8, 8}).size.x == 0);
    obskur::render::SplitSheets sheets;
    sheets[9][{2500, 0, 12, 14}] = images.front();
    CHECK(spriteFrame(images, &sheets, 9, {2500, 0}, {12, 14}) == images.front());
    CHECK(spriteFrame(images, &sheets, 9, {2501, 0}, {12, 14}).size.x == 0);
    CHECK(spriteFrame(images, &sheets, 9, {}, {}).size.x == 0);
}
