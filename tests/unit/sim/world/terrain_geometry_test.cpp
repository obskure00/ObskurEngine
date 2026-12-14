// Terrain to geometry (roadmap M2.3, ARCHITECTURE.md §10.2), 2:1 isometric: flat diamond tops at
// each cell's height, south and east cliff faces where that neighbour is lower, one row per
// level, with left, middle, right and single edge tiles, holes, the map edge, and seamless chunk
// borders.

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
constexpr obskur::world::TileId kEastLeft = 20, kEastMiddle = 21, kEastRight = 22, kEastSingle = 23;

TerrainStyle style() {
    TerrainStyle s;
    s.tops = {{kGrass}, {kDirt}, {}}; // terrain 2 has no top
    s.southCliff[0] = kLeft;
    s.southCliff[1] = kMiddle;
    s.southCliff[2] = kRight;
    s.southCliff[3] = kSingle;
    s.eastCliff[0] = kEastLeft;
    s.eastCliff[1] = kEastMiddle;
    s.eastCliff[2] = kEastRight;
    s.eastCliff[3] = kEastSingle;
    return s;
}

std::vector<TerrainQuad> faces(const ChunkGeometry& g, TerrainSurface surface) {
    std::vector<TerrainQuad> out;
    for (const TerrainQuad& q : g.quads) {
        if (q.surface == surface) out.push_back(q);
    }
    return out;
}

std::vector<TerrainQuad> south(const ChunkGeometry& g) {
    return faces(g, TerrainSurface::SouthFace);
}

std::vector<TerrainQuad> east(const ChunkGeometry& g) {
    return faces(g, TerrainSurface::EastFace);
}

const TerrainQuad* top(const ChunkGeometry& g, glm::ivec2 cell) {
    for (const TerrainQuad& q : g.quads) {
        if (q.surface == TerrainSurface::Top && q.cell == cell) return &q;
    }
    return nullptr;
}

} // namespace

TEST_CASE("a flat map gives one diamond top per cell and no faces") {
    TileMap map({.size = {4, 3}});
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, style());
    // The map edge at level 0 falls nowhere: no faces.
    CHECK(g.quads.size() == 12);
    CHECK(south(g).empty());
    CHECK(east(g).empty());
    const TerrainQuad* q = top(g, {2, 1});
    REQUIRE(q != nullptr);
    CHECK(q->pos == glm::ivec2(0, 24)); // ((cx − cy − 1)·T, (cx + cy)·T/2)
    CHECK(q->size == glm::ivec2(32, 16));
    CHECK(q->tile == kGrass);
    CHECK(q->plane == obskur::flatPlane(0.0f));
    // Columns from cell (0, 2) (x −48) to cell (3, 0) (x 32 + 32), rows from cell (0, 0) (0) to
    // cell (3, 2) (40 + 16).
    CHECK(g.boundsMin == glm::ivec2(-48, 0));
    CHECK(g.boundsMax == glm::ivec2(64, 56));
}

TEST_CASE("the §4.5 block: a top at z = 16, south faces at y = 32 and east faces at x = 32") {
    // The block covers x, y ∈ [0, 32) (cells 0–1 on both axes) one level up.
    TileMap map({.size = {4, 4}});
    map.fillLevel({0, 0}, {2, 2}, 1);
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, style());

    const TerrainQuad* upper = top(g, {1, 1});
    REQUIRE(upper != nullptr);
    CHECK(upper->pos == glm::ivec2(-16, 16 - 16)); // (cx + cy)·T/2 − z
    CHECK(upper->plane == obskur::flatPlane(16.0f));
    CHECK(upper->level == 1);
    // The block's top vertex is at row −16 (§4.5).
    CHECK(top(g, {0, 0})->pos == glm::ivec2(-16, -16));
    const TerrainQuad* ground = top(g, {2, 2});
    REQUIRE(ground != nullptr);
    CHECK(ground->pos == glm::ivec2(-16, 32));
    CHECK(ground->plane == obskur::flatPlane(0.0f));

    const auto s = south(g);
    REQUIRE(s.size() == 2); // cells (0, 1) and (1, 1)
    CHECK(s[0].cell == glm::ivec2(0, 1));
    CHECK(s[0].pos == glm::ivec2(-32, 0));
    CHECK(s[1].pos == glm::ivec2(-16, 8));
    for (const TerrainQuad& q : s) {
        CHECK(q.size == glm::ivec2(16, 8 + 16)); // T × (T/2 + L)
        CHECK(q.plane == obskur::southFacePlane(32.0f));
        CHECK(q.level == 0);
    }
    CHECK(s[0].edge == CliffEdge::Left);
    CHECK(s[0].tile == kLeft);
    CHECK(s[1].edge == CliffEdge::Right);
    CHECK(s[1].tile == kRight);

    const auto e = east(g);
    REQUIRE(e.size() == 2); // cells (1, 0) and (1, 1)
    CHECK(e[0].cell == glm::ivec2(1, 0));
    CHECK(e[0].pos == glm::ivec2(16, 0));
    CHECK(e[1].pos == glm::ivec2(0, 8));
    for (const TerrainQuad& q : e) {
        CHECK(q.size == glm::ivec2(16, 24));
        CHECK(q.plane == obskur::eastFacePlane(32.0f));
    }
    // An east face runs down-left: the south end is its left end.
    CHECK(e[0].edge == CliffEdge::Right);
    CHECK(e[0].tile == kEastRight);
    CHECK(e[1].edge == CliffEdge::Left);
    CHECK(e[1].tile == kEastLeft);

    // The two faces meet at the corner column x = 0 (world (32, 32)) without overlap.
    CHECK(s[1].pos.x + s[1].size.x == e[1].pos.x);
    // The south face's bottom row at its right end meets the ground (row 32).
    CHECK(s[1].pos.y + s[1].size.y == 32);
    // Nearness: everywhere on the face the face beats the ground (§4.5). Its pixels: for x ∈
    // [16, 32) at y = 32, screen column sx = x − 32 and rows sy ∈ [sx/2 + 16, sx/2 + 32).
    const obskur::NearnessPlane ground0 = obskur::flatPlane(0.0f);
    for (float sx = -15.5f; sx < 0.0f; sx += 1.0f) {
        for (float sy = sx / 2 + 16.25f; sy < sx / 2 + 32.0f; sy += 1.0f) {
            CHECK(s[1].plane.at({sx, sy}) > ground0.at({sx, sy}));
        }
    }
}

TEST_CASE("a drop of several levels gives one face row per level") {
    TileMap map({.size = {3, 4}});
    map.setLevel({1, 1}, 3); // a pillar of three levels
    map.setLevel({1, 2}, 1); // standing above a step of one
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, style());
    std::vector<TerrainQuad> s = south(g);
    // Pillar: levels 2 and 1 down to the step; step: level 0 down to the ground.
    REQUIRE(s.size() == 3);
    std::sort(s.begin(), s.end(), [](const auto& a, const auto& b) { return a.pos.y < b.pos.y; });
    CHECK(s[0].cell == glm::ivec2(1, 1));
    CHECK(s[0].level == 2);
    CHECK(s[0].pos == glm::ivec2(-16, 24 - 48)); // (cx + cy + 1)·T/2 − (level + 1)·L
    CHECK(s[1].level == 1);
    CHECK(s[1].pos == glm::ivec2(-16, 24 - 32));
    CHECK(s[2].cell == glm::ivec2(1, 2));
    CHECK(s[2].pos == glm::ivec2(-32, 32 - 16));
    for (const TerrainQuad& q : s) CHECK(q.edge == CliffEdge::Single);
    CHECK(s[0].plane == obskur::southFacePlane(32.0f));
    CHECK(s[2].plane == obskur::southFacePlane(48.0f));

    // East: the pillar falls three levels to the ground, the step one.
    std::vector<TerrainQuad> e = east(g);
    REQUIRE(e.size() == 4);
    std::sort(e.begin(), e.end(), [](const auto& a, const auto& b) { return a.pos.y < b.pos.y; });
    CHECK(e[0].pos == glm::ivec2(0, -24));
    CHECK(e[1].pos == glm::ivec2(0, -8));
    CHECK(e[2].cell == glm::ivec2(1, 1));
    CHECK(e[2].pos == glm::ivec2(0, 8));
    CHECK(e[3].cell == glm::ivec2(1, 2));
    CHECK(e[3].pos == glm::ivec2(-16, 16));
    for (const TerrainQuad& q : e) CHECK(q.plane == obskur::eastFacePlane(32.0f));
    // Level 0 runs from the step (left, the south end) to the pillar (right).
    CHECK(e[0].edge == CliffEdge::Single);
    CHECK(e[1].edge == CliffEdge::Single);
    CHECK(e[2].edge == CliffEdge::Right);
    CHECK(e[3].edge == CliffEdge::Left);
}

TEST_CASE("edges are chosen per row from the neighbours along the face") {
    // Row 1: levels 2 2 1 2 0 ... falling to level 0 in row 2.
    TileMap map({.size = {6, 3}});
    map.setLevel({0, 1}, 2);
    map.setLevel({1, 1}, 2);
    map.setLevel({2, 1}, 1);
    map.setLevel({3, 1}, 2);
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, style());
    const auto edgeAt = [&](int cx, int level) {
        for (const TerrainQuad& q : south(g)) {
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
    CHECK(south(g).size() == 7);
    // East faces where the next column is lower: cell 1 (level 1) and cell 3 (levels 1 and 0),
    // each alone along y.
    const auto e = east(g);
    REQUIRE(e.size() == 3);
    for (const TerrainQuad& q : e) CHECK(q.edge == CliffEdge::Single);
}

TEST_CASE("holes have no geometry, and faces fall to level 0 at holes and the map edge") {
    TileMap map({.size = {3, 3}});
    map.setLevel({1, 0}, 1);
    map.setLevel({1, 1}, kHole);
    map.setLevel({0, 2}, 2); // the last row: its south face falls past the map edge
    map.setLevel({2, 2}, 1); // the last column: its east face falls past the map edge
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, style());
    CHECK(top(g, {1, 1}) == nullptr);
    std::vector<TerrainQuad> s = south(g);
    REQUIRE(s.size() == 4);
    CHECK(s[0].cell == glm::ivec2(1, 0)); // over the hole, down to level 0
    CHECK(s[0].level == 0);
    CHECK(s[1].cell == glm::ivec2(0, 2));
    CHECK(s[2].cell == glm::ivec2(0, 2));
    CHECK(s[1].plane == obskur::southFacePlane(48.0f));
    CHECK(s[3].cell == glm::ivec2(2, 2));
    std::vector<TerrainQuad> e = east(g);
    REQUIRE(e.size() == 4);
    CHECK(e[0].cell == glm::ivec2(1, 0));
    CHECK(e[1].cell == glm::ivec2(0, 2)); // two levels down to (1, 2)
    CHECK(e[2].cell == glm::ivec2(0, 2));
    CHECK(e[1].plane == obskur::eastFacePlane(16.0f));
    CHECK(e[3].cell == glm::ivec2(2, 2)); // past the map edge
    CHECK(e[3].plane == obskur::eastFacePlane(48.0f));
}

TEST_CASE("terrain picks the top tile; variants are stable per cell; missing tiles are skipped") {
    TileMap map({.size = {8, 8}});
    map.fillTerrain({0, 0}, {8, 4}, 1); // dirt
    map.setTerrain({0, 7}, 2); // no top tiles
    TerrainStyle s = style();
    s.tops[0] = {kGrass, kGrass2};
    s.southCliff[1] = kNoTile; // no middle face tile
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
    const auto f = south(g);
    REQUIRE(f.size() == 2);
    CHECK(f[0].edge == CliffEdge::Left);
    CHECK(f[1].edge == CliffEdge::Right);
    // Cell (2, 6) also has a single east face.
    REQUIRE(east(g).size() == 1);
    CHECK(east(g)[0].tile == kEastSingle);
}

TEST_CASE("chunks cover the map without overlap and join across their borders") {
    TileMap map({.size = {40, 36}, .chunkSize = 16});
    // A cliff along row 15 (the last row of the first chunk row) spanning chunk columns, and
    // down the map's east edge over rows 0–15.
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
    CHECK(faceCount == 40 + 16);
    for (const TerrainQuad& q : all) {
        if (q.surface == TerrainSurface::SouthFace) {
            // Across the chunk border at column 16 the face continues: middle tiles on both
            // sides.
            if (q.cell.x == 15 || q.cell.x == 16) CHECK(q.edge == CliffEdge::Middle);
            if (q.cell.x == 0) CHECK(q.edge == CliffEdge::Left);
            if (q.cell.x == 39) CHECK(q.edge == CliffEdge::Right);
        } else if (q.surface == TerrainSurface::EastFace) {
            CHECK(q.cell.x == 39);
            if (q.cell.y == 15) CHECK(q.edge == CliffEdge::Left); // the south end
            if (q.cell.y == 0) CHECK(q.edge == CliffEdge::Right);
            if (q.cell.y > 0 && q.cell.y < 15) CHECK(q.edge == CliffEdge::Middle);
        }
    }
}
