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
using obskur::world::CellShape;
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
constexpr obskur::world::TileId kRampN = 30, kRampE = 31, kRampS = 32, kRampW = 33, kStairsN = 34,
                                kStairsS = 35;
constexpr obskur::world::TileId kSouthSideE = 40, kSouthSideW = 41, kEastSideN = 42,
                                kEastSideS = 43;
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
    s.ramp[0] = kRampN;
    s.ramp[1] = kRampE;
    s.ramp[2] = kRampS;
    s.ramp[3] = kRampW;
    s.stairs[0] = kStairsN;
    s.stairs[1] = kStairsS;
    s.rampSouthSide[0] = kSouthSideE;
    s.rampSouthSide[1] = kSouthSideW;
    s.rampEastSide[0] = kEastSideN;
    s.rampEastSide[1] = kEastSideS;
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

const TerrainQuad* slope(const ChunkGeometry& g, glm::ivec2 cell) {
    for (const TerrainQuad& q : g.quads) {
        if (q.surface == TerrainSurface::Slope && q.cell == cell) return &q;
    }
    return nullptr;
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

TEST_CASE("a ramp rising north is a general plane that joins the level above without a face") {
    // A plateau along row 1 at level 1, and a ramp in (2, 2) climbing north onto it.
    TileMap map({.size = {5, 5}});
    map.fillLevel({0, 0}, {5, 2}, 1);
    map.setShape({2, 2}, CellShape::RampN);
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, style());
    CHECK(top(g, {2, 2}) == nullptr);
    const TerrainQuad* r = slope(g, {2, 2});
    REQUIRE(r != nullptr);
    CHECK(r->tile == kRampN);
    // Corners NW (32, 32, 16), NE (48, 32, 16), SW (32, 48, 0), SE (48, 48, 0) project to
    // (0, 16), (16, 24), (−16, 40), (0, 48).
    CHECK(r->pos == glm::ivec2(-16, 16));
    CHECK(r->size == glm::ivec2(32, 32));
    // The plane gives each surface point its nearness x + y + z.
    for (const glm::vec3 p : {glm::vec3(40, 40, 8), glm::vec3(33, 47, 1), glm::vec3(47, 33, 15)}) {
        CHECK(r->plane.at(obskur::project(p)) == doctest::Approx(obskur::nearness(p)));
    }
    // The plateau cell above the ramp has no south face; its neighbours do, ending at the ramp.
    std::vector<TerrainQuad> s = south(g);
    REQUIRE(s.size() == 4);
    for (const TerrainQuad& q : s) CHECK(q.cell != glm::ivec2(2, 1));
    CHECK(s[1].cell == glm::ivec2(1, 1));
    CHECK(s[1].edge == CliffEdge::Right);
    CHECK(s[2].cell == glm::ivec2(3, 1));
    CHECK(s[2].edge == CliffEdge::Left);
    // The ramp's east side falls from level 1 (north) to 0 (south): one triangular row.
    const auto e = east(g);
    const auto side = std::find_if(e.begin(), e.end(),
                                   [](const TerrainQuad& q) { return q.cell == glm::ivec2(2, 2); });
    REQUIRE(side != e.end());
    CHECK(side->tile == kEastSideN);
    CHECK(side->level == 0);
    CHECK(side->pos == glm::ivec2(0, 24)); // the level-0 row box of the cell's east side
    CHECK(side->plane == obskur::eastFacePlane(48.0f));
}

TEST_CASE("ramps rising west are planes; with L = T, ramps rising south or east are edge-on") {
    TileMap map({.size = {6, 6}});
    map.setShape({1, 1}, CellShape::RampW);
    map.setShape({3, 1}, CellShape::RampE);
    map.setShape({1, 3}, CellShape::RampS);
    map.setShape({3, 3}, CellShape::StairsN);
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, style());

    const TerrainQuad* w = slope(g, {1, 1});
    REQUIRE(w != nullptr);
    CHECK(w->tile == kRampW);
    const glm::vec3 p{20.0f, 24.0f, 12.0f}; // u = 0.25 from the raised west edge
    CHECK(w->plane.at(obskur::project(p)) == doctest::Approx(obskur::nearness(p)));
    // Its south side falls from west to east: a triangle.
    const auto s = south(g);
    REQUIRE(s.size() == 3);
    CHECK(s[0].cell == glm::ivec2(1, 1));
    CHECK(s[0].tile == kSouthSideW);
    // The east ramp is seen edge-on: no top; its south side is a triangle, and its raised east
    // side a full cliff row.
    CHECK(slope(g, {3, 1}) == nullptr);
    CHECK(s[1].cell == glm::ivec2(3, 1));
    CHECK(s[1].tile == kSouthSideE);
    // The south ramp is edge-on too: its raised south side is a full cliff row.
    CHECK(slope(g, {1, 3}) == nullptr);
    CHECK(s[2].cell == glm::ivec2(1, 3));
    CHECK(s[2].tile == kSingle);
    CHECK(s[2].level == 0);
    const auto e = east(g);
    // RampE (3, 1): a full row; RampS (1, 3) and StairsN (3, 3): triangles on their east sides.
    REQUIRE(e.size() == 3);
    CHECK(e[0].cell == glm::ivec2(3, 1));
    CHECK(e[0].tile == kEastSingle);
    CHECK(e[1].cell == glm::ivec2(1, 3));
    CHECK(e[1].tile == kEastSideS);
    CHECK(e[2].cell == glm::ivec2(3, 3));
    CHECK(e[2].tile == kEastSideN);
    REQUIRE(slope(g, {3, 3}) != nullptr);
    CHECK(slope(g, {3, 3})->tile == kStairsN);
}

TEST_CASE("with L < T every ramp direction is visible") {
    TileMap map({.levelHeight = 8, .size = {4, 4}});
    map.setShape({1, 1}, CellShape::RampS);
    map.setShape({2, 2}, CellShape::RampE);
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, style());
    for (const glm::ivec2 cell : {glm::ivec2(1, 1), glm::ivec2(2, 2)}) {
        const TerrainQuad* r = slope(g, cell);
        REQUIRE(r != nullptr);
        const glm::vec3 p{
            float(cell.x) * 16 + 5, float(cell.y) * 16 + 9,
            *obskur::world::surfaceZ(map, cell, {float(cell.x) * 16 + 5, float(cell.y) * 16 + 9})};
        CHECK(r->plane.at(obskur::project(p)) == doctest::Approx(obskur::nearness(p)));
    }
    CHECK(slope(g, {1, 1})->tile == kRampS);
}

TEST_CASE("surfaceZ follows flat cells, ramps and holes") {
    TileMap map({.size = {4, 4}});
    map.setLevel({0, 0}, 2);
    map.setShape({2, 2}, CellShape::RampN);
    map.setShape({1, 2}, CellShape::RampE);
    map.setLevel({3, 3}, kHole);
    using obskur::world::surfaceZ;
    CHECK(*surfaceZ(map, {0, 0}, {8, 8}) == 32.0f);
    CHECK(*surfaceZ(map, {2, 2}, {40, 36}) == 12.0f); // a quarter of the way south
    CHECK(*surfaceZ(map, {2, 2}, {40, 48}) == 0.0f);
    CHECK(*surfaceZ(map, {1, 2}, {20, 40}) == 4.0f); // a quarter of the way east
    CHECK_FALSE(surfaceZ(map, {3, 3}, {56, 56}).has_value());
}

TEST_CASE("Cliff rules: the first matching rule picks the tile, else the plain edge tile") {
    using obskur::world::CliffEdge;
    using obskur::world::CliffRow;
    using obskur::world::CliffRule;
    using obskur::world::cliffTile;
    obskur::world::TerrainStyle style;
    for (int i = 0; i < 4; ++i) {
        style.southCliff[i] = obskur::world::TileId(10 + i);
        style.eastCliff[i] = obskur::world::TileId(20 + i);
    }
    style.cliffRules.push_back(
        {.south = true, .edge = 0, .row = CliffRow::Top, .terrain = 3, .tiles = {100}});
    style.cliffRules.push_back({.south = true, .row = CliffRow::Bottom, .tiles = {101, 102}});
    style.cliffRules.push_back({.south = false, .row = CliffRow::Middle, .tiles = {103}});
    const auto tile = [&](bool south, CliffEdge e, bool top, bool bottom, int terrain, int level) {
        return cliffTile(style, south, e, top, bottom, terrain, {4, 5}, 0, level);
    };
    CHECK(tile(true, CliffEdge::Left, true, false, 3, 2) == 100);
    CHECK(tile(true, CliffEdge::Left, true, false, 2, 2) == 10); // terrain differs: plain left
    CHECK(tile(true, CliffEdge::Middle, true, false, 3, 2) == 11); // edge differs: plain middle
    const auto bottom = tile(true, CliffEdge::Right, false, true, 0, 0);
    CHECK((bottom == 101 || bottom == 102));
    CHECK(tile(true, CliffEdge::Right, false, true, 0, 0) == bottom); // stable per cell and level
    CHECK(tile(false, CliffEdge::Single, false, false, 0, 1) == 103);
    CHECK(tile(false, CliffEdge::Single, true, true, 0, 1) == 23); // a single row is not middle
    // Variants differ across levels somewhere in a column.
    bool both = false;
    for (int level = 0; level < 16 && !both; ++level) {
        both = tile(true, CliffEdge::Middle, false, true, 0, level) !=
               tile(true, CliffEdge::Middle, false, true, 0, level + 1);
    }
    CHECK(both);
}

TEST_CASE("Cliff rules pick the tiles of a face's top, middle and bottom rows") {
    TileMap map({.size = {3, 3}});
    map.setLevel({1, 1}, 3); // three east and south rows
    map.setTerrain({1, 1}, 1);
    TerrainStyle s = style();
    using obskur::world::CliffRow;
    s.cliffRules.push_back({.south = true, .row = CliffRow::Top, .tiles = {50}});
    s.cliffRules.push_back({.south = true, .row = CliffRow::Bottom, .terrain = 1, .tiles = {51}});
    s.cliffRules.push_back({.south = false, .row = CliffRow::Middle, .tiles = {52}});
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, s);
    std::vector<TerrainQuad> sf = south(g);
    REQUIRE(sf.size() == 3);
    std::sort(sf.begin(), sf.end(), [](const auto& a, const auto& b) { return a.level > b.level; });
    CHECK(sf[0].tile == 50); // level 2: the top row
    CHECK(sf[1].tile == kSingle); // level 1: no rule, the plain tile
    CHECK(sf[2].tile == 51); // level 0: the bottom row on terrain 1
    std::vector<TerrainQuad> ef = east(g);
    REQUIRE(ef.size() == 3);
    std::sort(ef.begin(), ef.end(), [](const auto& a, const auto& b) { return a.level > b.level; });
    CHECK(ef[0].tile == kEastSingle);
    CHECK(ef[1].tile == 52);
    CHECK(ef[2].tile == kEastSingle);
}

TEST_CASE("terrain transitions: breaks at holes, slopes, different heights, floors and map edges") {
    TileMap map({.size = {2, 1}, .chunkSize = 1, .floors = 2});
    TerrainStyle s;
    s.tops = {{1}, {2}};
    s.transitions = {{1, 0, 2, 0, {3}}, {1, 0, 8, 0, {4}}};
    const glm::ivec2 c{0, 0}, other{1, 0};
    map.setTerrain(c, 1);
    map.setTerrain(c, 1, 1);
    map.setTerrain(other, 1, 1);
    auto check = [&](int tile) {
        const auto g = buildChunkGeometry(map, c, s);
        REQUIRE(g.quads.size() >= 2);
        CHECK(int(g.quads[0].tile) == tile);
        CHECK(g.quads[1].tile == 2);
    };
    check(3);
    map.setLevel(other, kHole);
    check(2);
    map.setLevel(other, 1);
    check(2);
    map.setLevel(other, 0);
    map.setShape(other, CellShape::RampE);
    check(2);
    map.setShape(other, CellShape::Full);
    map.setShape(c, CellShape::HalfStep);
    check(2);
    map.setShape(c, CellShape::Full);
    check(3);
}

TEST_CASE("terrain transitions: sparse rule precedence, weighted variants and legacy hash") {
    TileMap map({.size = {32, 3}});
    map.fillTerrain({0, 0}, {32, 1}, 1);
    map.fillTerrain({0, 2}, {32, 1}, 2);
    TerrainStyle s;
    s.tops = {{1, 2}};
    s.transitions = {{0, 1, 1, 0, {3, 4}}, {0, 2, 4, 0, {5}}};
    s.tiles.resize(6);
    s.tiles[3].topWeight = 3;
    const auto first = buildChunkGeometry(map, {}, s);
    REQUIRE(first.quads.size() == 32);
    int rare = 0;
    for (const auto& q : first.quads) {
        CHECK(q.tile == (obskur::world::cellHash(q.cell, 0) % 4 == 3 ? 4u : 3u));
        if (q.tile == 4) ++rare;
    }
    CHECK(rare > 0);
    CHECK(rare < 16);
    s.terrainSeed = 177;
    const auto seeded = buildChunkGeometry(map, {}, s);
    CHECK(seeded.quads != first.quads);
    CHECK(seeded.quads == buildChunkGeometry(map, {}, s).quads);
    s.transitions.clear();
    s.terrainSeed = 0;
    for (const auto& q : buildChunkGeometry(map, {}, s).quads) {
        CHECK(q.tile == 1 + obskur::world::cellHash(q.cell, 0) % 2);
    }
}
