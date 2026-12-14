#include "sim/world/terrain_walls.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <vector>

using namespace obskur::world;

namespace {

// Interior walls only (the map boundary has an unbounded span).
std::vector<WallSegment> interior(const std::vector<WallSegment>& walls) {
    std::vector<WallSegment> out;
    for (const WallSegment& w : walls) {
        if (w.zTop < kUnboundedZ) out.push_back(w);
    }
    return out;
}

std::vector<WallSegment> boundary(const std::vector<WallSegment>& walls) {
    std::vector<WallSegment> out;
    for (const WallSegment& w : walls) {
        if (w.zTop >= kUnboundedZ) out.push_back(w);
    }
    return out;
}

} // namespace

TEST_CASE("a flat map has only its boundary, one segment per side") {
    const TileMap map({.size = {6, 4}});
    const auto walls = buildChunkWalls(map, {0, 0});
    CHECK(interior(walls).empty());
    const auto b = boundary(walls);
    REQUIRE(b.size() == 4u);
    // West side x = 0 and east side x = 96, both the full map height of 64.
    CHECK(std::count(b.begin(), b.end(),
                     WallSegment{{0, 0}, {0, 64}, -kUnboundedZ, kUnboundedZ, false}) == 1);
    CHECK(std::count(b.begin(), b.end(),
                     WallSegment{{96, 0}, {96, 64}, -kUnboundedZ, kUnboundedZ, false}) == 1);
    CHECK(std::count(b.begin(), b.end(),
                     WallSegment{{0, 0}, {96, 0}, -kUnboundedZ, kUnboundedZ, false}) == 1);
    CHECK(std::count(b.begin(), b.end(),
                     WallSegment{{0, 64}, {96, 64}, -kUnboundedZ, kUnboundedZ, false}) == 1);
}

TEST_CASE("walls appear where the height grid changes, merged into contours") {
    TileMap map({.size = {8, 8}});
    map.fillLevel({2, 2}, {3, 2}, 1); // a 3×2 plateau, one level (16) high
    const auto walls = interior(buildChunkWalls(map, {0, 0}));
    // Four sides of the plateau, each one merged segment spanning z [0, 16).
    REQUIRE(walls.size() == 4u);
    for (const WallSegment& w : walls) {
        CHECK(w.zBottom == 0.0f);
        CHECK(w.zTop == 16.0f);
    }
    const std::vector<WallSegment> expected{
        {{32, 32}, {32, 64}, 0, 16}, // west side, x = 2·16
        {{80, 32}, {80, 64}, 0, 16}, // east side, x = 5·16
        {{32, 32}, {80, 32}, 0, 16}, // north side
        {{32, 64}, {80, 64}, 0, 16}, // south side
    };
    for (const WallSegment& e : expected) CHECK(std::count(walls.begin(), walls.end(), e) == 1);

    // A taller pillar on the plateau: its walls span from the plateau top up, and where it sits
    // on the plateau's edge the wall spans from the ground.
    map.setLevel({4, 3}, 3);
    const auto tall = interior(buildChunkWalls(map, {0, 0}));
    CHECK(std::count(tall.begin(), tall.end(), WallSegment{{64, 48}, {64, 64}, 16, 48}) == 1);
    CHECK(std::count(tall.begin(), tall.end(), WallSegment{{80, 48}, {80, 64}, 0, 48}) == 1);
}

TEST_CASE("a ramp joins its upper level without a wall and its sides follow the slope") {
    TileMap map({.size = {6, 6}});
    map.fillLevel({0, 0}, {6, 2}, 1); // upper ground in the north two rows
    map.setShape({2, 2}, CellShape::RampN); // a ramp at level 0 rising north to level 1
    const auto walls = interior(buildChunkWalls(map, {0, 0}));
    // No wall between the ramp's top and the upper ground (y = 32, x ∈ [32, 48)).
    for (const WallSegment& w : walls) {
        const bool onRampTop = w.a.y == 32.0f && w.b.y == 32.0f && w.a.x >= 32.0f && w.b.x <= 48.0f;
        CHECK_FALSE(onRampTop);
    }
    // The cliff along y = 32 is split around the ramp.
    CHECK(std::count(walls.begin(), walls.end(), WallSegment{{0, 32}, {32, 32}, 0, 16}) == 1);
    CHECK(std::count(walls.begin(), walls.end(), WallSegment{{48, 32}, {96, 32}, 0, 16}) == 1);
    // The ramp's west side (x = 32) rises in kWallStep pieces: four pieces with growing tops.
    std::vector<float> tops;
    for (const WallSegment& w : walls) {
        if (w.a.x == 32.0f && w.b.x == 32.0f && w.a.y >= 32.0f && w.b.y <= 48.0f)
            tops.push_back(w.zTop);
    }
    std::sort(tops.begin(), tops.end());
    REQUIRE(tops.size() == 4u);
    CHECK(tops[0] == doctest::Approx(2.0f));
    CHECK(tops[3] == doctest::Approx(14.0f));
}

TEST_CASE("chunks own their east and south edges, holes read as level 0") {
    TileMap map({.size = {40, 8}, .chunkSize = 32});
    map.setLevel({31, 4}, 2); // on the chunk border: its east edge belongs to chunk 0
    map.setLevel({33, 4}, kHole);
    const auto c0 = interior(buildChunkWalls(map, {0, 0}));
    const auto c1 = interior(buildChunkWalls(map, {1, 0}));
    CHECK(std::count(c0.begin(), c0.end(), WallSegment{{512, 64}, {512, 80}, 0, 32}) == 1);
    CHECK(std::count(c1.begin(), c1.end(), WallSegment{{512, 64}, {512, 80}, 0, 32}) == 0);
    // The hole makes no wall: it counts as level 0 like the ground around it.
    for (const WallSegment& w : c1) CHECK_FALSE((w.a.x >= 528.0f && w.a.x <= 544.0f));
    // The map's west boundary only in chunk 0, its east boundary only in chunk 1.
    CHECK(boundary(buildChunkWalls(map, {0, 0})).size() == 3u);
    CHECK(boundary(buildChunkWalls(map, {1, 0})).size() == 3u);
}
