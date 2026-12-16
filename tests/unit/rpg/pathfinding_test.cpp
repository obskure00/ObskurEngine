// Pathfinding (roadmap M13.2): A* finds optimal paths across levels and floors (checked against
// a Dijkstra flow field), string-pulling, the path service's budget and cache, flow fields, and
// the §19 pathfinding budget on a 128×128 map.

#include "rpg/ai/nav_grid.hpp"
#include "rpg/ai/pathfinding.hpp"
#include "sim/world/tile_map.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <random>
#include <vector>

using namespace obskur;
using rpg::FlowField;
using rpg::NavAgent;
using rpg::NavCell;
using rpg::NavGrid;
using rpg::PathService;
using rpg::PathStatus;

#if defined(__SANITIZE_ADDRESS__)
#define OBSKUR_TEST_SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define OBSKUR_TEST_SANITIZED 1
#endif
#endif

namespace {

world::TileMap flatMap(glm::ivec2 size, int floors = 1) {
    world::TileMapDesc d;
    d.size = size;
    d.floors = floors;
    return world::TileMap(d);
}

bool contains(const std::vector<NavCell>& cells, NavCell c) {
    return std::find(cells.begin(), cells.end(), c) != cells.end();
}

// Random terrain: blocks raised one or two levels, some ramps down from them.
world::TileMap randomMap(glm::ivec2 size, std::uint32_t seed, int blocks) {
    world::TileMap map = flatMap(size);
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> px(0, size.x - 1);
    std::uniform_int_distribution<int> py(0, size.y - 1);
    std::uniform_int_distribution<int> extent(1, 6);
    std::uniform_int_distribution<int> lvl(1, 2);
    for (int i = 0; i < blocks; ++i) {
        const glm::ivec2 at{px(rng), py(rng)};
        const glm::ivec2 sz{extent(rng), extent(rng)};
        const int level = lvl(rng);
        map.fillLevel(at, sz, static_cast<std::uint8_t>(level));
        // A ramp down the block's west side, from level - 1.
        const glm::ivec2 ramp{at.x - 1, at.y + sz.y / 2};
        if (level == 1 && map.contains(ramp) && map.level(ramp) == 0) {
            map.setShape(ramp, world::CellShape::RampE);
        }
    }
    return map;
}

} // namespace

TEST_CASE("pathfinding: the way up a plateau goes by its ramp, and is optimal") {
    // A plateau at level 1 on x >= 8, with a ramp at (7, 8) rising east.
    world::TileMap map = flatMap({16, 10});
    map.fillLevel({8, 0}, {8, 10}, 1);
    map.setShape({7, 8}, world::CellShape::RampE);
    const NavGrid grid = NavGrid::build(map, {}, NavAgent{});

    const NavCell from{{2, 1}, 0};
    const NavCell to{{12, 1}, 0};
    const auto path = rpg::findPath(grid, from, to);
    REQUIRE(path);
    CHECK(path->cells.front() == from);
    CHECK(path->cells.back() == to);
    CHECK(contains(path->cells, NavCell{{7, 8}, 0}));
    const FlowField field = FlowField::build(grid, to);
    CHECK(path->cost == doctest::Approx(*field.cost(from)).epsilon(1e-4));
    // The smoothed path starts and ends at the two cells and passes the ramp.
    REQUIRE(path->points.size() >= 3);
    CHECK(path->points.front() == grid.point(from));
    CHECK(path->points.back() == grid.point(to));
    for (std::size_t i = 0; i + 1 < path->points.size(); ++i) {
        CHECK(rpg::walkableLine(grid, *grid.locate(path->points[i]),
                                *grid.locate(path->points[i + 1])));
    }
}

TEST_CASE("pathfinding: A* matches Dijkstra on random terrain") {
    for (std::uint32_t seed = 1; seed <= 6; ++seed) {
        const world::TileMap map = randomMap({24, 24}, seed, 14);
        const NavGrid grid = NavGrid::build(map, {}, NavAgent{});
        std::mt19937 rng(seed * 77u);
        std::uniform_int_distribution<int> p(0, 23);
        for (int i = 0; i < 12; ++i) {
            const NavCell a{{p(rng), p(rng)}, 0};
            const NavCell b{{p(rng), p(rng)}, 0};
            if (!grid.walkable(a) || !grid.walkable(b)) continue;
            const FlowField field = FlowField::build(grid, b);
            const auto path = rpg::findPath(grid, a, b);
            const auto best = field.cost(a);
            REQUIRE(path.has_value() == best.has_value());
            if (path) CHECK(path->cost == doctest::Approx(*best).epsilon(1e-4));
        }
    }
}

TEST_CASE("pathfinding: across a bridge and under it") {
    world::TileMap map = flatMap({7, 5}, 2);
    map.fillLevel({0, 0}, {2, 5}, 2);
    map.fillLevel({5, 0}, {2, 5}, 2);
    map.fillLevel({0, 0}, {7, 5}, world::kHole, 1);
    map.fillLevel({2, 2}, {3, 1}, 2, 1);
    const NavGrid grid = NavGrid::build(map, {}, NavAgent{});

    const auto over = rpg::findPath(grid, {{0, 2}, 0}, {{6, 2}, 0});
    REQUIRE(over);
    CHECK(contains(over->cells, NavCell{{3, 2}, 1}));
    CHECK(over->points.size() == 2); // one straight walk over the bridge

    const auto under = rpg::findPath(grid, {{3, 0}, 0}, {{3, 4}, 0});
    REQUIRE(under);
    CHECK(contains(under->cells, NavCell{{3, 2}, 0}));
    CHECK(under->points.size() == 2);
}

TEST_CASE("pathfinding: string-pulling keeps corners and drops the rest") {
    world::TileMap map = flatMap({10, 10});
    const NavGrid open = NavGrid::build(map, {}, NavAgent{});
    const auto straight = rpg::findPath(open, {{0, 0}, 0}, {{7, 3}, 0});
    REQUIRE(straight);
    CHECK(straight->points.size() == 2);
    CHECK_FALSE(rpg::walkableLine(open, {{0, 0}, 0}, {{12, 3}, 0}));

    // A wall of level-2 cells at x = 4..5, y = 0..6: round its southern end.
    map.fillLevel({4, 0}, {2, 7}, 2);
    const NavGrid grid = NavGrid::build(map, {}, NavAgent{});
    CHECK_FALSE(rpg::walkableLine(grid, {{1, 1}, 0}, {{8, 1}, 0}));
    const auto around = rpg::findPath(grid, {{1, 1}, 0}, {{8, 1}, 0});
    REQUIRE(around);
    CHECK(around->points.size() >= 3);
    CHECK(around->points.size() <= 4);
    for (const glm::vec3& p : around->points) {
        const NavCell c = *grid.locate(p);
        CHECK(grid.walkable(c));
    }
    // Authored links stay as waypoints.
    NavGrid linked = NavGrid::build(map, {}, NavAgent{});
    linked.addLink({.from = {{3, 1}, 0}, .to = {{6, 1}, 0}, .kind = rpg::NavLinkKind::Jump});
    const auto jump = rpg::findPath(linked, {{1, 1}, 0}, {{8, 1}, 0});
    REQUIRE(jump);
    CHECK(jump->points.size() == 4);
    CHECK(jump->points[1] == linked.point({{3, 1}, 0}));
    CHECK(jump->points[2] == linked.point({{6, 1}, 0}));
}

TEST_CASE("path service: budget per step, cache, release and failures") {
    world::TileMap map = flatMap({48, 48});
    map.fillLevel({20, 0}, {2, 44}, 2); // a long wall: a long search
    const NavGrid grid = NavGrid::build(map, {}, NavAgent{});
    PathService service(grid, 50);

    const auto id = service.request(grid.point({{2, 2}, 0}), grid.point({{40, 2}, 0}));
    CHECK(service.status(id) == PathStatus::Pending);
    int steps = 0;
    while (service.status(id) == PathStatus::Pending && steps < 1000) {
        service.step();
        CHECK(service.lastExpansions() <= 50);
        ++steps;
    }
    CHECK(steps > 1);
    REQUIRE(service.status(id) == PathStatus::Found);
    const auto direct = rpg::findPath(grid, {{2, 2}, 0}, {{40, 2}, 0});
    CHECK(service.path(id)->cost == doctest::Approx(direct->cost));

    // The same request again: answered from the cache, sharing the path.
    const auto again = service.request(NavCell{{2, 2}, 0}, NavCell{{40, 2}, 0});
    CHECK(service.status(again) == PathStatus::Found);
    CHECK(service.path(again) == service.path(id));
    CHECK(service.cacheHits() == 1);

    // Unreachable and off-grid requests fail; released requests are forgotten.
    const auto wall = service.request(NavCell{{2, 2}, 0}, NavCell{{20, 5}, 0});
    CHECK(service.status(wall) == PathStatus::Pending); // the wall top is walkable, but cut off
    const auto off = service.request(glm::vec3{-50.0f, 0.0f, 0.0f}, grid.point({{1, 1}, 0}));
    CHECK(service.status(off) == PathStatus::Failed);
    for (int i = 0; i < 200 && service.pending() > 0; ++i) service.step();
    CHECK(service.status(wall) == PathStatus::Failed);
    service.release(id);
    CHECK(service.status(id) == PathStatus::Unknown);

    // After invalidate the cache is gone.
    service.invalidate();
    const auto fresh = service.request(NavCell{{2, 2}, 0}, NavCell{{40, 2}, 0});
    CHECK(service.status(fresh) == PathStatus::Pending);
}

TEST_CASE("flow field: costs, directions and links") {
    world::TileMap map = flatMap({12, 6});
    map.fillLevel({6, 0}, {6, 6}, 2); // a cliff: the east is cut off
    NavGrid grid = NavGrid::build(map, {}, NavAgent{});
    const NavCell target{{1, 3}, 0};
    FlowField field = FlowField::build(grid, target);
    CHECK(*field.cost(target) == 0.0f);
    CHECK(*field.cost({{4, 3}, 0}) == doctest::Approx(48.0f));
    CHECK(*field.next({{4, 3}, 0}) == NavCell{{3, 3}, 0});
    CHECK_FALSE(field.cost({{8, 3}, 0}));
    const glm::vec2 d = field.direction(grid.point({{4, 3}, 0}));
    CHECK(d.x == doctest::Approx(-1.0f));
    CHECK(d.y == doctest::Approx(0.0f));
    CHECK(field.direction(grid.point(target)) == glm::vec2{0.0f, 0.0f});

    // A drop link from the cliff top brings the east in.
    grid.addLink({.from = {{6, 3}, 0}, .to = {{5, 3}, 0}, .kind = rpg::NavLinkKind::Drop});
    field = FlowField::build(grid, target);
    CHECK(field.cost({{8, 3}, 0}));
    CHECK(*field.next({{6, 3}, 0}) == NavCell{{5, 3}, 0});
    // Limited range.
    const FlowField near = FlowField::build(grid, target, 40.0f);
    CHECK(near.cost({{3, 3}, 0}));
    CHECK_FALSE(near.cost({{5, 3}, 0}));
}

TEST_CASE("path service: the pathfinding budget holds on a 128x128 map (benchmark)") {
    const world::TileMap map = randomMap({128, 128}, 42, 400);
    const NavGrid grid = NavGrid::build(map, {}, NavAgent{});
    PathService service(grid);
    std::mt19937 rng(7);
    std::uniform_int_distribution<int> p(0, 127);
    int requested = 0;
    while (requested < 200) {
        const NavCell a{{p(rng), p(rng)}, 0};
        const NavCell b{{p(rng), p(rng)}, 0};
        if (!grid.walkable(a) || !grid.walkable(b)) continue;
        service.request(a, b);
        ++requested;
    }
    std::vector<double> ms;
    for (int i = 0; i < 100000 && service.pending() > 0; ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        service.step();
        const auto t1 = std::chrono::steady_clock::now();
        ms.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
        CHECK(service.lastExpansions() <= service.budget());
    }
    CHECK(service.pending() == 0);
    std::sort(ms.begin(), ms.end());
    const double median = ms[ms.size() / 2];
    const double p95 = ms[ms.size() * 95 / 100];
    MESSAGE("pathfinding: ", ms.size(), " steps, median ", median, " ms, p95 ", p95, " ms");
    // Timing is only meaningful in optimised builds without sanitizers. The median is checked
    // (shared CI machines have noisy outliers); the p95 is reported.
#if defined(NDEBUG) && !defined(OBSKUR_TEST_SANITIZED)
    CHECK(median <= 0.5);
#endif
}
