#include "rpg/ai/nav_grid.hpp"
#include "sim/world/terrain_walls.hpp"
#include "sim/world/tile_map.hpp"

#include <doctest/doctest.h>

#include <vector>

using namespace obskur;
using rpg::NavAgent;
using rpg::NavCell;
using rpg::NavGrid;

namespace {

constexpr int kE = 0, kS = 1, kW = 2, kN = 3, kSE = 4;

world::TileMap flatMap(glm::ivec2 size, int floors = 1, int chunk = 32) {
    world::TileMapDesc d;
    d.size = size;
    d.floors = floors;
    d.chunkSize = chunk;
    return world::TileMap(d);
}

std::vector<NavCell> neighbours(const NavGrid& g, NavCell n) {
    std::vector<NavCell> out;
    g.forEachNeighbour(n, [&](NavCell to, float) { out.push_back(to); });
    return out;
}

bool hasNeighbour(const NavGrid& g, NavCell n, NavCell to) {
    for (const NavCell& c : neighbours(g, n)) {
        if (c == to) return true;
    }
    return false;
}

} // namespace

TEST_CASE("nav grid: flat ground is walkable; clearance keeps large agents off the boundary") {
    const world::TileMap map = flatMap({5, 4});
    const NavGrid small = NavGrid::build(map, {}, NavAgent{});
    CHECK(small.debugString(0) == ".....\n.....\n.....\n.....\n");
    // Eight neighbours in the middle, three in a corner.
    CHECK(neighbours(small, {{2, 2}, 0}).size() == 8);
    CHECK(neighbours(small, {{0, 0}, 0}).size() == 3);

    NavAgent big;
    big.radius = 10.0f;
    const NavGrid large = NavGrid::build(map, {}, big);
    CHECK(large.debugString(0) == "#####\n#...#\n#...#\n#####\n");
}

TEST_CASE("nav grid: cliffs cut moves, ramps and stairs join levels, edges keep wide agents back") {
    // A plateau at level 1 on x >= 4, a ramp rising east at (3, 1), stairs rising north at
    // (5, 3) up to a level-2 platform at (5, 2).
    world::TileMap map = flatMap({7, 5});
    map.fillLevel({4, 0}, {3, 5}, 1);
    map.setShape({3, 1}, world::CellShape::RampE);
    map.setLevel({5, 3}, 1);
    map.setShape({5, 3}, world::CellShape::StairsN);
    map.setLevel({5, 2}, 2);

    const NavGrid g = NavGrid::build(map, {}, NavAgent{});
    // No move straight up the cliff.
    CHECK(g.moveFloor({{3, 0}, 0}, kE) == -1);
    CHECK(g.moveFloor({{4, 0}, 0}, kW) == -1);
    // Up the ramp: ground → ramp → plateau, both ways.
    CHECK(g.moveFloor({{2, 1}, 0}, kE) == 0);
    CHECK(g.moveFloor({{3, 1}, 0}, kE) == 0);
    CHECK(g.moveFloor({{4, 1}, 0}, kW) == 0);
    // Not over the ramp's sides.
    CHECK(g.moveFloor({{3, 1}, 0}, kN) == -1);
    CHECK(g.moveFloor({{3, 1}, 0}, kS) == -1);
    // Up the stairs onto the platform, not from its side.
    CHECK(g.moveFloor({{5, 4}, 0}, kN) == 0);
    CHECK(g.moveFloor({{5, 3}, 0}, kN) == 0);
    CHECK(g.moveFloor({{4, 2}, 0}, kE) == -1);
    // Diagonals never cut the cliff's corner.
    CHECK(g.moveFloor({{3, 2}, 0}, kSE) == -1);
    CHECK(*g.z({{3, 1}, 0}) == doctest::Approx(8.0f));

    // A wide agent stays off the plateau's rim (the drop) and the cliff's foot.
    NavAgent wide;
    wide.radius = 9.0f;
    const NavGrid w = NavGrid::build(map, {}, wide);
    CHECK_FALSE(w.walkable({{4, 4}, 0}));
    CHECK_FALSE(w.walkable({{3, 3}, 0}));
    CHECK(w.walkable({{1, 2}, 0}));
}

TEST_CASE("nav grid: a bridge over walkable ground") {
    // Plateaus at level 2 on x <= 1 and x >= 5; a bridge on floor 1 along row 2 joins them,
    // over ground at level 0.
    world::TileMap map = flatMap({7, 5}, 2);
    map.fillLevel({0, 0}, {2, 5}, 2);
    map.fillLevel({5, 0}, {2, 5}, 2);
    map.fillLevel({0, 0}, {7, 5}, world::kHole, 1);
    map.fillLevel({2, 2}, {3, 1}, 2, 1);

    const NavGrid g = NavGrid::build(map, {}, NavAgent{});
    CHECK(g.debugString(1) == "       \n       \n  ...  \n       \n       \n");
    CHECK(g.debugString(0) == ".......\n.......\n.......\n.......\n.......\n");
    // Onto the bridge from the west plateau, across it, and off on the east plateau.
    CHECK(g.moveFloor({{1, 2}, 0}, kE) == 1);
    CHECK(g.moveFloor({{3, 2}, 1}, kE) == 1);
    CHECK(g.moveFloor({{4, 2}, 1}, kE) == 0);
    CHECK(g.moveFloor({{5, 2}, 0}, kW) == 1);
    // No walking off the bridge's sides.
    CHECK(g.moveFloor({{3, 2}, 1}, kN) == -1);
    // Underneath, the ground carries on.
    CHECK(g.moveFloor({{3, 1}, 0}, kS) == 0);
    CHECK(g.moveFloor({{3, 2}, 0}, kS) == 0);
    CHECK(g.locate({56.0f, 40.0f, 32.0f}) == NavCell{{3, 2}, 1});
    CHECK(g.locate({56.0f, 40.0f, 0.0f}) == NavCell{{3, 2}, 0});

    // A tall agent cannot walk under the deck.
    NavAgent tall;
    tall.height = 30.0f;
    const NavGrid t = NavGrid::build(map, {}, tall);
    CHECK_FALSE(t.walkable({{3, 2}, 0}));
    CHECK(t.walkable({{3, 1}, 0}));
    CHECK(t.walkable({{3, 2}, 1}));
}

TEST_CASE("nav grid: a lintel blocking only the higher end stops both directions") {
    world::TileMap map = flatMap({4, 3});
    map.setShape({1, 1}, world::CellShape::RampE);
    map.fillLevel({2, 0}, {2, 3}, 1);
    const NavGrid open = NavGrid::build(map, {}, {});
    REQUIRE(open.moveFloor({{1, 1}, 0}, kE) == 0);
    REQUIRE(open.moveFloor({{2, 1}, 0}, kW) == 0);
    // At centre height 8 the agent fits under z=36. At 16 it does not.
    const std::vector<world::WallSegment> lintel{
        {.a = {32, 16}, .b = {32, 32}, .zBottom = 36, .zTop = 42, .ledge = false}};
    const NavGrid closed = NavGrid::build(map, lintel, {});
    CHECK(closed.moveFloor({{1, 1}, 0}, kE) == -1);
    CHECK(closed.moveFloor({{2, 1}, 0}, kW) == -1);
}

TEST_CASE("nav grid: colliders block moves through them") {
    const world::TileMap map = flatMap({6, 3});
    // A fence along x = 48 over rows 0..1, two units high: too high to step over.
    const std::vector<world::WallSegment> fence{
        {.a = {48.0f, 0.0f}, .b = {48.0f, 32.0f}, .zBottom = 0.0f, .zTop = 10.0f, .ledge = false}};
    const NavGrid g = NavGrid::build(map, fence, NavAgent{});
    CHECK(g.moveFloor({{2, 0}, 0}, kE) == -1);
    CHECK(g.moveFloor({{2, 1}, 0}, kE) == -1);
    CHECK(g.moveFloor({{2, 2}, 0}, kE) == 0);
    // A low kerb is a step.
    const std::vector<world::WallSegment> kerb{
        {.a = {48.0f, 0.0f}, .b = {48.0f, 32.0f}, .zBottom = 0.0f, .zTop = 3.0f, .ledge = false}};
    CHECK(NavGrid::build(map, kerb, NavAgent{}).moveFloor({{2, 0}, 0}, kE) == 0);
}

TEST_CASE("nav grid: authored links and costs") {
    world::TileMap map = flatMap({4, 1});
    map.fillLevel({0, 0}, {2, 1}, 2);
    NavGrid g = NavGrid::build(map, {}, NavAgent{});
    CHECK_FALSE(hasNeighbour(g, {{1, 0}, 0}, {{2, 0}, 0}));
    g.addLink({.from = {{1, 0}, 0}, .to = {{2, 0}, 0}, .kind = rpg::NavLinkKind::Drop});
    CHECK(hasNeighbour(g, {{1, 0}, 0}, {{2, 0}, 0}));
    CHECK_FALSE(hasNeighbour(g, {{2, 0}, 0}, {{1, 0}, 0})); // one way
    g.addLink({.from = {{0, 0}, 0},
               .to = {{3, 0}, 0},
               .kind = rpg::NavLinkKind::Ladder,
               .cost = 100.0f,
               .twoWay = true});
    float cost = 0.0f;
    g.forEachNeighbour({{3, 0}, 0}, [&](NavCell to, float c) {
        if (to == NavCell{{0, 0}, 0}) cost = c;
    });
    CHECK(cost == doctest::Approx(100.0f));
    // A link off the grid is ignored.
    g.addLink({.from = {{9, 0}, 0}, .to = {{2, 0}, 0}});
    CHECK(g.links().size() == 2);
}

TEST_CASE("nav grid: a chunk rebuild matches a full build") {
    world::TileMap map = flatMap({12, 12}, 1, 4);
    NavGrid g = NavGrid::build(map, {}, NavAgent{});
    // Raise a row of cells inside chunk (1, 1), on its west border.
    map.fillLevel({4, 5}, {3, 1}, 2);
    g.rebuildChunk(map, {1, 1});
    const NavGrid fresh = NavGrid::build(map, {}, NavAgent{});
    CHECK(g.debugString(0) == fresh.debugString(0));
    for (int y = 0; y < 12; ++y) {
        for (int x = 0; x < 12; ++x) {
            for (int d = 0; d < 8; ++d) {
                CHECK(g.moveFloor({{x, y}, 0}, d) == fresh.moveFloor({{x, y}, 0}, d));
            }
        }
    }
    CHECK(g.moveFloor({{4, 4}, 0}, kS) == -1);
    CHECK(g.moveFloor({{3, 5}, 0}, kE) == -1);
}
