// Terrain geometry to render quads (roadmap M2.3, ARCHITECTURE.md §10.4): rects relative to the
// chunk anchor, tile regions, surface kinds and nearness planes with ε for faces.

#include "render/terrain_quads.hpp"

#include <doctest/doctest.h>

#include <vector>

using obskur::render::AtlasRegion;
using obskur::render::QuadInstance;
using obskur::render::SurfaceKind;
using obskur::world::TerrainQuad;
using obskur::world::TerrainSurface;

TEST_CASE("terrain quads become instances relative to the chunk anchor") {
    obskur::world::ChunkGeometry g;
    g.quads.push_back({.pos = {512, 480},
                       .size = {16, 16},
                       .tile = 1,
                       .surface = TerrainSurface::Top,
                       .plane = obskur::flatPlane(16.0f)});
    g.quads.push_back({.pos = {528, 496},
                       .size = {16, 16},
                       .tile = 0,
                       .surface = TerrainSurface::SouthFace,
                       .plane = obskur::southFacePlane(528.0f)});
    g.quads.push_back({.pos = {0, 0}, .size = {16, 16}, .tile = 7}); // no such tile
    const std::vector<AtlasRegion> tiles{
        {.page = 2, .pos = {40, 60}, .size = {16, 16}, .capacity = {16, 16}},
        {.page = 0, .pos = {0, 18}, .size = {16, 16}, .capacity = {16, 16}},
    };
    std::vector<QuadInstance> out;
    obskur::render::appendTerrainQuads(g, tiles, {512, 464}, out);
    REQUIRE(out.size() == 2);
    CHECK(out[0].rect[0] == 0);
    CHECK(out[0].rect[1] == 16);
    CHECK(out[0].rect[2] == 16);
    CHECK(out[0].uv[1] == 18);
    CHECK(obskur::render::surfaceKind(out[0]) == SurfaceKind::Flat);
    CHECK(obskur::render::nearnessPlane(out[0]) == obskur::flatPlane(16.0f));
    CHECK(out[1].rect[0] == 16);
    CHECK(out[1].rect[1] == 32);
    CHECK(out[1].page == 2);
    CHECK(obskur::render::surfaceKind(out[1]) == SurfaceKind::Upright);
    CHECK(obskur::render::nearnessPlane(out[1]) ==
          obskur::southFacePlane(528.0f).biased(obskur::kUprightBias));
}

TEST_CASE("picking finds the terrain surface that wins the depth test at a pixel") {
    // The §4.5 block: cells 0–1 on both axes one level up, on a 4×4 map.
    obskur::world::TileMap map({.size = {4, 4}});
    map.fillLevel({0, 0}, {2, 2}, 1);
    obskur::world::TerrainStyle style;
    style.tops = {{0}};
    for (int i = 0; i < 4; ++i) {
        style.southCliff[i] = 1;
        style.eastCliff[i] = 2;
    }
    const auto g = obskur::world::buildChunkGeometry(map, {0, 0}, style);
    // Tile regions on pages 0 (top), 1 (south) and 2 (east), each at the origin of its page;
    // the opacity test applies each tile's surface mask (texel centres times 4).
    const std::vector<AtlasRegion> tiles{
        {.page = 0, .pos = {0, 0}, .size = {32, 16}, .capacity = {32, 16}},
        {.page = 1, .pos = {0, 0}, .size = {16, 24}, .capacity = {16, 24}},
        {.page = 2, .pos = {0, 0}, .size = {16, 24}, .capacity = {16, 24}},
    };
    const obskur::render::TexelOpaque opaque = [](int page, glm::ivec2 t) {
        if (page == 0) {
            const int u4 = 4 * t.y + 2 * t.x - 29, v4 = 4 * t.y - 2 * t.x + 33;
            return u4 >= 0 && u4 < 64 && v4 >= 0 && v4 < 64;
        }
        const int depth4 = page == 1 ? 4 * t.y - 2 * t.x + 1 : 4 * t.y + 2 * t.x - 29;
        return depth4 >= 0 && depth4 < 64;
    };
    const auto pick = [&](glm::ivec2 pixel) {
        std::optional<obskur::render::TerrainPick> best;
        obskur::render::pickTerrain(g, tiles, pixel, opaque, best);
        return best;
    };
    // The block's top at (0, −8): z = 16, n = 2·(−7.5) + 48.
    const auto top = pick({0, -8});
    REQUIRE(top.has_value());
    CHECK(top->quad.surface == TerrainSurface::Top);
    CHECK(top->nearness == doctest::Approx(33.0f));
    CHECK(top->world.z == doctest::Approx(16.0f));
    // The south face at (−8, 20): y = 32, ε on the nearness only.
    const auto south = pick({-8, 20});
    REQUIRE(south.has_value());
    CHECK(south->quad.surface == TerrainSurface::SouthFace);
    CHECK(south->world.y == doctest::Approx(32.0f));
    CHECK(south->nearness ==
          doctest::Approx(obskur::southFacePlane(32.0f).at({-7.5f, 20.5f}) + obskur::kUprightBias));
    // The east face at (8, 20): x = 32.
    const auto east = pick({8, 20});
    REQUIRE(east.has_value());
    CHECK(east->quad.surface == TerrainSurface::EastFace);
    CHECK(east->world.x == doctest::Approx(32.0f));
    // The ground in front of the block at (0, 40): the centre (0.5, 40.5) shows (40.75, 40.25, 0).
    const auto ground = pick({0, 40});
    REQUIRE(ground.has_value());
    CHECK(ground->quad.cell == glm::ivec2(2, 2));
    CHECK(ground->world == glm::vec3(40.75f, 40.25f, 0.0f));
    // Outside the map: nothing.
    CHECK_FALSE(pick({-100, -100}).has_value());
}
