// Steering (roadmap M13.2): movers follow paths through Box2D, keep apart, and stop when
// stunned; followers walk the leader's trail and wait at their spacing.

#include "rpg/ai/nav_grid.hpp"
#include "rpg/ai/pathfinding.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/combat/damage.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

using namespace obskur;
using physics::Body;
using rpg::NavCell;
using rpg::NavGrid;
using rpg::NavMover;
using scene::Transform;

namespace {

constexpr float kDt = 1.0f / 60.0f;

world::TileMap wallMap() {
    // A wall of level-2 cells at x = 6..7, y = 0..9, on a 16×14 map: the way east goes round
    // its southern end.
    world::TileMapDesc d;
    d.size = {16, 14};
    world::TileMap map(d);
    map.fillLevel({6, 0}, {2, 10}, 2);
    return map;
}

struct World {
    world::TileMap map = wallMap();
    scene::Scene scene;
    NavGrid grid;

    World() {
        scene.setMap(map);
        grid = NavGrid::build(map, {}, rpg::NavAgent{});
        rpg::addSteering(scene);
    }
    entt::entity agent(NavCell at) {
        const entt::entity e = scene.spawn(grid.point(at));
        scene.registry().emplace<Body>(e);
        scene.registry().emplace<NavMover>(e);
        return e;
    }
    glm::vec3 pos(entt::entity e) {
        const auto& t = scene.registry().get<Transform>(e);
        return {t.x, t.y, t.z};
    }
    void go(entt::entity e, NavCell to) {
        const auto at = grid.locate(pos(e));
        const auto path = rpg::findPath(grid, *at, to);
        REQUIRE(path);
        rpg::setPath(scene.registry().get<NavMover>(e), path->points);
    }
    void run(int steps) {
        for (int i = 0; i < steps; ++i) scene.step(kDt);
    }
};

} // namespace

TEST_CASE("steering: a mover follows its path round a wall and arrives") {
    World w;
    const entt::entity a = w.agent({{2, 2}, 0});
    const NavCell goal{{12, 2}, 0};
    w.go(a, goal);
    float deepest = 0.0f;
    for (int i = 0; i < 600 && !w.scene.registry().get<NavMover>(a).arrived; ++i) {
        w.run(1);
        deepest = std::max(deepest, w.pos(a).y);
    }
    CHECK(w.scene.registry().get<NavMover>(a).arrived);
    CHECK(glm::length(glm::vec2(w.pos(a)) - glm::vec2(w.grid.point(goal))) < 4.0f);
    CHECK(deepest > 10.0f * 16.0f); // it went round the wall's end
    CHECK(w.pos(a).z == doctest::Approx(0.0f));
    w.run(2);
    CHECK(glm::length(w.scene.registry().get<Body>(a).velocity) == doctest::Approx(0.0f));
}

TEST_CASE("steering: movers heading for one spot keep apart; dead movers stop") {
    World w;
    const entt::entity a = w.agent({{2, 11}, 0});
    const entt::entity b = w.agent({{2, 12}, 0});
    w.go(a, {{12, 11}, 0});
    w.go(b, {{12, 11}, 0});
    w.run(360);
    CHECK(glm::length(glm::vec2(w.pos(a)) - glm::vec2(w.pos(b))) > 6.0f);
    CHECK(w.pos(a).x > 150.0f);
    CHECK(w.pos(b).x > 150.0f);

    const entt::entity c = w.agent({{2, 6}, 0});
    w.go(c, {{2, 11}, 0});
    w.scene.registry().emplace<rpg::Dead>(c);
    const glm::vec3 before = w.pos(c);
    w.run(30);
    CHECK(glm::length(w.pos(c) - before) < 0.5f);
}

TEST_CASE("steering: a follower walks the leader's trail and waits at its spacing") {
    World w;
    const entt::entity leader = w.agent({{2, 2}, 0});
    const entt::entity follower = w.agent({{2, 1}, 0});
    auto& f = w.scene.registry().emplace<rpg::Follower>(follower);
    f.leader = leader;
    w.go(leader, {{12, 2}, 0});
    float deepest = 0.0f;
    for (int i = 0; i < 900; ++i) {
        w.run(1);
        deepest = std::max(deepest, w.pos(follower).y);
    }
    CHECK(w.scene.registry().get<NavMover>(leader).arrived);
    // Round the wall like the leader, and now waiting behind it.
    CHECK(deepest > 10.0f * 16.0f);
    const float gap = glm::length(glm::vec2(w.pos(follower)) - glm::vec2(w.pos(leader)));
    CHECK(gap <= 22.0f);
    CHECK(gap >= 6.0f);
    CHECK(w.scene.registry().get<NavMover>(follower).arrived);

    // A warp clears the trail.
    w.scene.teleport(leader, w.grid.point({{14, 12}, 0}));
    w.run(1);
    CHECK(w.scene.registry().get<rpg::Follower>(follower).crumbs.size() == 1);
}
