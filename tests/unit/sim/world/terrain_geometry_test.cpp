// Terrain to geometry (roadmap M2.3, ARCHITECTURE.md §10.2): flat tops at each cell's height,
// cliff faces where the south neighbour is lower, one row per level, with left, middle, right
// and single edge tiles, holes, the map edge, and seamless chunk borders.

#include "sim/world/terrain_geometry.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <ostream> // doctest prints glm vectors through operator<< (MSVC needs it)
#include <vector>

namespace {

using obskur::world::buildChunkGeometry;
using obskur::world::ChunkGeometry;
using obskur::world::CliffEdge;
using obskur::world::kHole;
using obskur::world::kNoTile;
using obskur::world::TerrainQuad;
using obskur::world::TerrainStyle;
using obskur::world::TerrainSurface;
using obskur::world::TileMap;

constexpr obskur::world::TileId kGrass = 1, kGrass2 = 2, kDirt = 3;
constexpr obskur::world::TileId kLeft = 10, kMiddle = 11, kRight = 12, kSingle = 13;

TerrainStyle style() {
    TerrainStyle s;
    s.tops = {{kGrass}, {kDirt}, {}}; // terrain 2 has no top
    s.cliff[0] = kLeft;
    s.cliff[1] = kMiddle;
    s.cliff[2] = kRight;
    s.cliff[3] = kSingle;
    return s;
}

std::vector<TerrainQuad> faces(const ChunkGeometry& g) {
    std::vector<TerrainQuad> out;
    for (const TerrainQuad& q : g.quads) {
        if (q.surface == TerrainSurface::Face) out.push_back(q);
    }
    return out;
}

const TerrainQuad* top(const ChunkGeometry& g, glm::ivec2 cell) {
    for (const TerrainQuad& q : g.quads) {
        if (q.surface == TerrainSurface::Top && q.cell == cell) return &q;
    }
    return nullptr;
}

} // namespace

TEST_CASE("a flat map gives one flat top per cell and no faces") {
    TileMap map({.size = {4, 3}});
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, style());
    // The southern map edge at level 0 falls nowhere: no faces.
    CHECK(g.quads.size() == 12);
    CHECK(faces(g).empty());
    const TerrainQuad* q = top(g, {2, 1});
    REQUIRE(q != nullptr);
    CHECK(q->pos == glm::ivec2(32, 16));
    CHECK(q->size == glm::ivec2(16, 16));
    CHECK(q->tile == kGrass);
    CHECK(q->plane == obskur::flatPlane(0.0f));
    CHECK(g.boundsMin == glm::ivec2(0, 0));
    CHECK(g.boundsMax == glm::ivec2(64, 48));
}

TEST_CASE("the §4.5 two-level map: tops at z = 16 and a cliff face at y = 32") {
    // Upper level over rows 0–1 (y ∈ [0, 32)), ground below: the worked example.
    TileMap map({.size = {6, 5}});
    map.fillLevel({0, 0}, {6, 2}, 1);
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, style());

    const TerrainQuad* upper = top(g, {3, 1});
    REQUIRE(upper != nullptr);
    CHECK(upper->pos == glm::ivec2(48, 16 - 16)); // y − z = 16 − 16
    CHECK(upper->plane == obskur::flatPlane(16.0f));
    CHECK(upper->level == 1);
    const TerrainQuad* ground = top(g, {3, 2});
    REQUIRE(ground != nullptr);
    CHECK(ground->pos == glm::ivec2(48, 32));
    CHECK(ground->plane == obskur::flatPlane(0.0f));

    const auto f = faces(g);
    REQUIRE(f.size() == 6); // one per column of row 1
    for (const TerrainQuad& q : f) {
        CHECK(q.cell.y == 1);
        CHECK(q.pos.y == 16); // rows 16..31: from z = 16 at y = 32 down to the ground
        CHECK(q.size == glm::ivec2(16, 16));
        CHECK(q.plane == obskur::uprightPlane(32.0f));
        CHECK(q.level == 0);
    }
    CHECK(f.front().edge == CliffEdge::Left);
    CHECK(f.front().tile == kLeft);
    CHECK(f[2].edge == CliffEdge::Middle);
    CHECK(f.back().edge == CliffEdge::Right);
    CHECK(f.back().tile == kRight);
    // The face's bottom row meets the ground top's first row.
    CHECK(f.front().pos.y + f.front().size.y == top(g, {0, 2})->pos.y);
    // Nearness: on the face's rows the face beats the ground and the upper top (§4.5).
    for (float sy = 16.5f; sy < 32.0f; sy += 1.0f) {
        CHECK(f.front().plane.at({0, sy}) > obskur::flatPlane(0.0f).at({0, sy}));
    }
}

TEST_CASE("a drop of several levels gives one face row per level") {
    TileMap map({.size = {3, 4}});
    map.setLevel({1, 1}, 3); // a pillar of three levels
    map.setLevel({1, 2}, 1); // standing above a step of one
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, style());
    std::vector<TerrainQuad> f = faces(g);
    // Pillar: levels 2 and 1 down to the step; step: level 0 down to the ground.
    REQUIRE(f.size() == 3);
    std::sort(f.begin(), f.end(), [](const auto& a, const auto& b) { return a.pos.y < b.pos.y; });
    CHECK(f[0].cell == glm::ivec2(1, 1));
    CHECK(f[0].level == 2);
    CHECK(f[0].pos == glm::ivec2(16, 32 - 48)); // y0 = 32, z ∈ [32, 48)
    CHECK(f[1].level == 1);
    CHECK(f[1].pos == glm::ivec2(16, 32 - 32));
    CHECK(f[2].cell == glm::ivec2(1, 2));
    CHECK(f[2].pos == glm::ivec2(16, 48 - 16));
    for (const TerrainQuad& q : f) CHECK(q.edge == CliffEdge::Single);
    CHECK(f[0].plane == obskur::uprightPlane(32.0f));
    CHECK(f[2].plane == obskur::uprightPlane(48.0f));
}

TEST_CASE("edges are chosen per row from the west and east neighbours") {
    // Row 1: levels 2 2 1 2 0 ... falling to level 0 in row 2.
    TileMap map({.size = {6, 3}});
    map.setLevel({0, 1}, 2);
    map.setLevel({1, 1}, 2);
    map.setLevel({2, 1}, 1);
    map.setLevel({3, 1}, 2);
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, style());
    const auto edgeAt = [&](int cx, int level) {
        for (const TerrainQuad& q : faces(g)) {
            if (q.cell == glm::ivec2(cx, 1) && q.level == level) return q.edge;
        }
        FAIL("no face at column " << cx << ", level " << level);
        return CliffEdge::Single;
    };
    // Level 1 (the upper row): cells 0, 1 and 3 have it; 2 does not.
    CHECK(edgeAt(0, 1) == CliffEdge::Left);
    CHECK(edgeAt(1, 1) == CliffEdge::Right);
    CHECK(edgeAt(3, 1) == CliffEdge::Single);
    // Level 0: cells 0 to 3 all have it.
    CHECK(edgeAt(0, 0) == CliffEdge::Left);
    CHECK(edgeAt(1, 0) == CliffEdge::Middle);
    CHECK(edgeAt(2, 0) == CliffEdge::Middle);
    CHECK(edgeAt(3, 0) == CliffEdge::Right);
    CHECK(faces(g).size() == 7);
}

TEST_CASE("holes have no geometry, and faces fall to level 0 at holes and the map edge") {
    TileMap map({.size = {3, 3}});
    map.setLevel({1, 0}, 1);
    map.setLevel({1, 1}, kHole);
    map.setLevel({0, 2}, 2); // the last row: its face falls past the map edge
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, style());
    CHECK(top(g, {1, 1}) == nullptr);
    std::vector<TerrainQuad> f = faces(g);
    REQUIRE(f.size() == 3);
    CHECK(f[0].cell == glm::ivec2(1, 0)); // over the hole, down to level 0
    CHECK(f[0].level == 0);
    CHECK(f[1].cell == glm::ivec2(0, 2));
    CHECK(f[2].cell == glm::ivec2(0, 2));
    CHECK(f[1].plane == obskur::uprightPlane(48.0f));
}

TEST_CASE("terrain picks the top tile; variants are stable per cell; missing tiles are skipped") {
    TileMap map({.size = {8, 8}});
    map.fillTerrain({0, 0}, {8, 4}, 1); // dirt
    map.setTerrain({0, 7}, 2);          // no top tiles
    TerrainStyle s = style();
    s.tops[0] = {kGrass, kGrass2};
    s.cliff[1] = kNoTile; // no middle face tile
    map.fillLevel({0, 6}, {3, 1}, 1);
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, s);
    CHECK(top(g, {3, 2})->tile == kDirt);
    CHECK(top(g, {0, 7}) == nullptr);
    int grass = 0, grass2 = 0;
    for (const TerrainQuad& q : g.quads) {
        if (q.tile == kGrass) ++grass;
        if (q.tile == kGrass2) ++grass2;
    }
    CHECK(grass > 0);
    CHECK(grass2 > 0);
    // The same map gives the same choice.
    CHECK(buildChunkGeometry(map, {0, 0}, s).quads == g.quads);
    // Row 6, columns 0..2: left, (no middle tile), right.
    const auto f = faces(g);
    REQUIRE(f.size() == 2);
    CHECK(f[0].edge == CliffEdge::Left);
    CHECK(f[1].edge == CliffEdge::Right);
}

TEST_CASE("chunks cover the map without overlap and join across their borders") {
    TileMap map({.size = {40, 36}, .chunkSize = 16});
    // A cliff along row 15 (the last row of the first chunk row) spanning chunk columns.
    map.fillLevel({0, 0}, {40, 16}, 1);
    int tops = 0, faceCount = 0;
    std::vector<TerrainQuad> all;
    const glm::ivec2 chunks = map.chunkCount();
    CHECK(chunks == glm::ivec2(3, 3));
    for (int cy = 0; cy < chunks.y; ++cy) {
        for (int cx = 0; cx < chunks.x; ++cx) {
            const ChunkGeometry g = buildChunkGeometry(map, {cx, cy}, style());
            for (const TerrainQuad& q : g.quads) {
                CHECK(map.chunkOf(q.cell) == glm::ivec2(cx, cy));
                CHECK(q.pos.x >= g.boundsMin.x);
                CHECK(q.pos.y >= g.boundsMin.y);
                CHECK(q.pos.x + q.size.x <= g.boundsMax.x);
                CHECK(q.pos.y + q.size.y <= g.boundsMax.y);
                (q.surface == TerrainSurface::Top ? tops : faceCount) += 1;
                all.push_back(q);
            }
        }
    }
    CHECK(tops == 40 * 36);
    CHECK(faceCount == 40);
    // Across the chunk border at column 16 the face continues: middle tiles on both sides.
    for (const TerrainQuad& q : all) {
        if (q.surface != TerrainSurface::Face) continue;
        if (q.cell.x == 15 || q.cell.x == 16) CHECK(q.edge == CliffEdge::Middle);
        if (q.cell.x == 0) CHECK(q.edge == CliffEdge::Left);
        if (q.cell.x == 39) CHECK(q.edge == CliffEdge::Right);
    }
}
