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
