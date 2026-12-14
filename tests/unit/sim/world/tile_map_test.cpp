// The runtime map model (roadmap M2.3, ARCHITECTURE.md §10.1, §10.4): floors of height, shape
// and terrain, out-of-map reads, and the 32×32 chunk partition.

#include "sim/world/tile_map.hpp"

#include <doctest/doctest.h>

#include <ostream> // doctest prints glm vectors through operator<< (MSVC needs it)

using obskur::world::CellShape;
using obskur::world::kHole;
using obskur::world::TileMap;

TEST_CASE("a new tile map is flat, full and terrain 0, with the given metrics") {
    const TileMap map({.tileSize = 16, .levelHeight = 12, .size = {40, 20}, .floors = 2});
    CHECK(map.tileSize() == 16);
    CHECK(map.levelHeight() == 12);
    CHECK(map.size() == glm::ivec2(40, 20));
    CHECK(map.chunkSize() == 32);
    CHECK(map.floorCount() == 2);
    for (int f = 0; f < 2; ++f) {
        CHECK(map.floor(f).height.size() == 800);
        CHECK(map.level({39, 19}, f) == 0);
        CHECK(map.shape({0, 0}, f) == CellShape::Full);
        CHECK(map.terrain({5, 5}, f) == 0);
    }
}

TEST_CASE("cells are read and written per floor; outside the map is a hole") {
    TileMap map({.size = {8, 6}, .floors = 2});
    map.setLevel({3, 2}, 2);
    map.setShape({3, 2}, CellShape::RampN);
    map.setTerrain({3, 2}, 7);
    map.setLevel({3, 2}, kHole, 1);
    CHECK(map.level({3, 2}) == 2);
    CHECK(map.topZ({3, 2}) == 32);
    CHECK(map.shape({3, 2}) == CellShape::RampN);
    CHECK(map.terrain({3, 2}) == 7);
    CHECK(map.level({3, 2}, 1) == kHole);
    CHECK(map.level({3, 3}) == 0);
    CHECK(map.floor(0).height[map.index({3, 2})] == 2); // row-major: cy·width + cx

    for (glm::ivec2 outside : {glm::ivec2(-1, 0), glm::ivec2(8, 0), glm::ivec2(0, 6)}) {
        CHECK_FALSE(map.contains(outside));
        CHECK(map.level(outside) == kHole);
        map.setLevel(outside, 3); // ignored
    }
    CHECK(map.level({3, 2}, 5) == kHole); // no such floor

    map.fillLevel({-2, 4}, {4, 10}, 1); // clipped to the map
    CHECK(map.level({0, 4}) == 1);
    CHECK(map.level({1, 5}) == 1);
    CHECK(map.level({2, 5}) == 0);
    map.fillTerrain({6, 0}, {2, 1}, 9);
    CHECK(map.terrain({7, 0}) == 9);
}

TEST_CASE("the map splits into 32×32 chunks, the last ones partial") {
    const TileMap map({.size = {70, 33}});
    CHECK(map.chunkCount() == glm::ivec2(3, 2));
    CHECK(map.chunkOf({0, 0}) == glm::ivec2(0, 0));
    CHECK(map.chunkOf({31, 31}) == glm::ivec2(0, 0));
    CHECK(map.chunkOf({32, 0}) == glm::ivec2(1, 0));
    CHECK(map.chunkOf({69, 32}) == glm::ivec2(2, 1));
    CHECK(map.chunkFirstCell({2, 1}) == glm::ivec2(64, 32));
    CHECK(map.chunkCellCount({0, 0}) == glm::ivec2(32, 32));
    CHECK(map.chunkCellCount({2, 1}) == glm::ivec2(6, 1));
    // Every cell lies in exactly the chunk chunkOf names.
    int cells = 0;
    for (int cy = 0; cy < 2; ++cy) {
        for (int cx = 0; cx < 3; ++cx) {
            const glm::ivec2 n = map.chunkCellCount({cx, cy});
            cells += n.x * n.y;
        }
    }
    CHECK(cells == 70 * 33);
}
