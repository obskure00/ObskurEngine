// Palette cycling and swaps (roadmap M8.6, ARCHITECTURE.md §9.11): the cycle clock, the exact
// key matching, the 1-based tables and how sprites and tiles name them.

#include "render/extract.hpp"
#include "render/terrain_quads.hpp"
#include "sim/fx/palette.hpp"
#include "sim/scene/map_loader.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/tiled_map.hpp"

#include <doctest/doctest.h>

#include <vector>

using namespace obskur;
using fx::PaletteCycle;
using fx::PaletteSwap;

namespace {

constexpr glm::u8vec3 kA{200, 40, 10};
constexpr glm::u8vec3 kB{230, 110, 20};
constexpr glm::u8vec3 kC{250, 190, 60};

} // namespace

TEST_CASE("palette: the cycle steps with time and wraps around its keys") {
    const PaletteCycle lava{.keys = {kA, kB, kC}, .stepSeconds = 0.25f};
    CHECK(fx::cycleStep(lava, 0.0) == 0);
    CHECK(fx::cycleStep(lava, 0.24) == 0);
    CHECK(fx::cycleStep(lava, 0.26) == 1);
    CHECK(fx::cycleStep(lava, 0.6) == 2);
    CHECK(fx::cycleStep(lava, 0.8) == 0);
    CHECK(fx::cycleStep(lava, 1e6 + 0.3) == fx::cycleStep(lava, 0.3 + 1e6));
    CHECK(fx::cycleStep(PaletteCycle{.keys = {kA, kB}, .stepSeconds = 0.0f}, 5.0) == 0);
    CHECK(fx::cycleStep(PaletteCycle{}, 5.0) == 0);
}

TEST_CASE("palette: keys match exactly, cycle, then swap") {
    const PaletteCycle lava{.keys = {kA, kB, kC}, .stepSeconds = 0.25f};
    CHECK(fx::applyPalette(kA, &lava, 1, nullptr) == kB);
    CHECK(fx::applyPalette(kC, &lava, 1, nullptr) == kA);
    CHECK(fx::applyPalette(kB, &lava, 2, nullptr) == kA);
    // One code off is not a key.
    CHECK(fx::applyPalette({201, 40, 10}, &lava, 1, nullptr) == glm::u8vec3(201, 40, 10));
    const PaletteSwap team{.pairs = {{kB, {20, 60, 220}}, {{9, 9, 9}, {1, 2, 3}}}};
    CHECK(fx::applyPalette(kB, nullptr, 0, &team) == glm::u8vec3(20, 60, 220));
    CHECK(fx::applyPalette({9, 9, 9}, nullptr, 0, &team) == glm::u8vec3(1, 2, 3));
    // The swap sees the cycled colour.
    CHECK(fx::applyPalette(kA, &lava, 1, &team) == glm::u8vec3(20, 60, 220));
    CHECK(fx::applyPalette(kC, &lava, 0, &team) == kC);
}

TEST_CASE("palette: tables are 1-based, capped, and every change is a new revision") {
    fx::PaletteTables t;
    CHECK(t.cycle(1) == nullptr);
    const std::uint64_t r0 = t.revision();
    t.setCycle(3, {.keys = {kA, kB}});
    CHECK(t.revision() != r0);
    CHECK(t.cycles().size() == 3u);
    CHECK(t.cycle(1)->keys.empty());
    CHECK(t.cycle(3)->keys.size() == 2u);
    t.setCycle(0, {.keys = {kA}}); // not a table
    t.setCycle(16, {.keys = {kA}}); // past the 15 cycle tables
    CHECK(t.cycles().size() == 3u);
    PaletteSwap big;
    big.pairs.resize(20, {kA, kB});
    t.setSwap(255, big);
    CHECK(t.swaps().size() == 255u);
    CHECK(t.swap(255)->pairs.size() == 16u);
    fx::PaletteTables other;
    other.setCycle(1, {});
    CHECK(other.revision() != t.revision()); // unique across table sets
}

TEST_CASE("palette: sprites and Tiled tiles name their tables in the quads") {
    scene::Scene s;
    const auto e = s.spawn({0.0f, 0.0f, 0.0f});
    s.registry().emplace<scene::Sprite>(e, scene::Sprite{.pivot = {4, 7}, .cycle = 2, .swap = 17});
    render::AtlasRegion r;
    r.size = r.capacity = {8, 8};
    const std::vector<render::AtlasRegion> images{r};
    FrameArena arena;
    render::RenderList list;
    render::extract(s, {.origin = {-50, -50}, .target = {100, 100}, .images = images}, arena, list);
    REQUIRE(list.quads().size() == 1u);
    CHECK(list.quads()[0].palette == render::paletteBits(2, 17));
    CHECK(render::paletteBits(2, 17) == (2u | 17u << 8));

    world::TiledMap tiled;
    tiled.tiles.resize(2);
    world::Property cycle;
    cycle.name = "cycle";
    cycle.type = "int";
    cycle.number = 4;
    tiled.tiles[1].properties.push_back(cycle);
    const world::TerrainStyle style = scene::terrainStyleOf(tiled);
    CHECK(style.draw(0)->cycle == 0);
    CHECK(style.draw(1)->cycle == 4);
    world::TerrainStyle flat;
    flat.tops = {{1}};
    flat.tiles = style.tiles;
    const world::TileMap map({.size = {2, 2}});
    const world::ChunkGeometry g = world::buildChunkGeometry(map, {0, 0}, flat);
    REQUIRE(!g.quads.empty());
    std::vector<render::QuadInstance> quads;
    render::appendTerrainQuads(g, std::vector<render::AtlasRegion>{r, r}, {0, 0}, quads);
    REQUIRE(quads.size() == g.quads.size());
    for (const auto& q : quads) CHECK(q.palette == render::paletteBits(4, 0));
}
