// The physics height-rule suite (ARCHITECTURE.md §8.2, §8.3, §10.6; roadmap M3.6): one test per
// row of the §8.2 table, plus ramps, bridges and stacked floors. Every test runs the real scene:
// Box2D with the pre-solve rule, then the vertical solver.

#include "sim/physics/body.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_walls.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <vector>

using namespace obskur;
using physics::Body;
using physics::BodyHeight;
using physics::LedgePolicy;
using physics::ZSpan;
using scene::Scene;
using scene::Transform;

namespace {

constexpr float kDt = 1.0f / 60.0f;

struct World {
    Scene scene;

    explicit World(const world::TileMap& map) { scene.setMap(map); }

    entt::entity body(glm::vec3 pos, Body b = {}) {
        const auto e = scene.spawn(pos);
        b.groundZ = pos.z;
        scene.registry().emplace<Body>(e, b);
        return e;
    }
    void run(int steps) {
        for (int i = 0; i < steps; ++i) scene.step(kDt);
    }
    Transform& t(entt::entity e) { return scene.registry().get<Transform>(e); }
    Body& b(entt::entity e) { return scene.registry().get<Body>(e); }
};

// West half at level 0, east half (x ≥ 64) one level up: a cliff along x = 64.
world::TileMap cliffMap(int levelHeight = 16) {
    world::TileMap map({.levelHeight = levelHeight, .size = {8, 8}});
    map.fillLevel({4, 0}, {4, 8}, 1);
    return map;
}

// A river (cells 3–8) between two plateaus three levels high (z = 48), crossed by a bridge deck
// on floor 1 along row 3 (y ∈ [48, 64)).
world::TileMap bridgeMap() {
    world::TileMap map({.size = {12, 8}, .floors = 2});
    map.fillLevel({0, 0}, {3, 8}, 3);
    map.fillLevel({9, 0}, {3, 8}, 3);
    map.fillLevel({0, 0}, {12, 8}, world::kHole, 1);
    map.fillLevel({3, 3}, {6, 1}, 3, 1);
    return map;
}

} // namespace

TEST_CASE("the contact rule of §8.2") {
    const ZSpan cliff{0.0f, 16.0f, true};
    BodyHeight walker{.z = 0.0f, .height = 24.0f, .stepUp = 4.0f};
    CHECK(physics::blocks(walker, cliff));                            // cliff from below
    CHECK_FALSE(physics::blocks(walker, ZSpan{0.0f, 4.0f, true}));    // a 4-unit step
    CHECK(physics::blocks(walker, ZSpan{0.0f, 5.0f, true}));          // one unit too high
    CHECK_FALSE(physics::blocks(walker, ZSpan{40.0f, 48.0f, true}));  // a deck above the head
    CHECK(physics::blocks(walker, ZSpan{20.0f, 28.0f, true}));        // a beam at head height
    BodyHeight jumper = walker;
    jumper.z = 13.0f;
    jumper.onGround = false;
    CHECK_FALSE(physics::blocks(jumper, cliff)); // high enough: passes over the edge
    BodyHeight onTop{.z = 16.0f, .height = 24.0f, .stepUp = 4.0f};
    CHECK_FALSE(physics::blocks(onTop, cliff)); // fall policy: walks off
    onTop.ledge = LedgePolicy::Block;
    CHECK(physics::blocks(onTop, cliff)); // block policy: held at the edge
    CHECK_FALSE(physics::blocks(onTop, ZSpan{0.0f, 16.0f, false})); // not a ledge (bridge end)
    CHECK_FALSE(physics::blocks(onTop, ZSpan{12.0f, 16.0f, true})); // a small step down is fine
    BodyHeight a{.z = 0.0f, .height = 24.0f};
    BodyHeight b{.z = 48.0f, .height = 24.0f};
    CHECK_FALSE(physics::overlaps(a, b));
    b.z = 20.0f;
    CHECK(physics::overlaps(a, b));
}

TEST_CASE("§8.2 row 1: walking into a 16 unit cliff from below is blocked") {
    World w(cliffMap());
    const auto e = w.body({40.0f, 64.0f, 0.0f}, Body{.velocity = {60.0f, 0.0f}});
    w.run(60);
    CHECK(w.t(e).x < 64.0f - 3.9f);
    CHECK(w.t(e).z == 0.0f);
    CHECK(w.b(e).onGround);
}

TEST_CASE("§8.2 row 2: walking up a 4 unit step passes and snaps up") {
    World w(cliffMap(4)); // levels 4 units high
    const auto e = w.body({40.0f, 64.0f, 0.0f}, Body{.velocity = {60.0f, 0.0f}});
    w.run(60);
    CHECK(w.t(e).x > 90.0f);
    CHECK(w.t(e).z == 4.0f);
    CHECK(w.b(e).onGround);
    // And back down: the step down snaps without falling.
    w.b(e).velocity = {-60.0f, 0.0f};
    w.run(60);
    CHECK(w.t(e).x < 45.0f);
    CHECK(w.t(e).z == 0.0f);
    CHECK(w.b(e).onGround);
}

TEST_CASE("a body pushing against a cliff can still jump onto it") {
    // Pressed against the cliff, the body barely moves, so Box2D would recycle the contact and
    // skip the height rule; the world turns recycling off.
    World w(cliffMap());
    const auto e = w.body({48.0f, 32.0f, 0.0f}, Body{.velocity = {60.0f, 0.0f}});
    w.run(40);
    CHECK(w.t(e).x == doctest::Approx(60.0f).epsilon(0.01));
    CHECK(w.t(e).z == 0.0f);
    w.b(e).vz = 160.0f;
    w.run(60);
    CHECK(w.b(e).onGround);
    CHECK(w.t(e).z == 16.0f);
    CHECK(w.t(e).x > 70.0f);
}

TEST_CASE("§8.2 row 3: jumping high enough at a ledge lands on the upper level") {
    World w(cliffMap());
    const auto e = w.body({40.0f, 64.0f, 0.0f}, Body{.velocity = {60.0f, 0.0f}});
    struct Landings {
        int count = 0;
        float speed = 0.0f;
        void on(const physics::Landed& l) {
            ++count;
            speed = l.speed;
        }
    } landings;
    w.scene.events().sink<physics::Landed>().connect<&Landings::on>(landings);
    w.run(10); // run up to x ≈ 50
    w.b(e).vz = 160.0f; // jump: apex about 21 units
    float apex = 0.0f;
    for (int i = 0; i < 60; ++i) {
        w.run(1);
        apex = std::max(apex, w.t(e).z);
    }
    CHECK(apex > 16.0f);
    CHECK(w.t(e).x > 70.0f); // passed over the cliff
    CHECK(w.t(e).z == 16.0f);
    CHECK(w.b(e).onGround);
    CHECK(landings.count == 1);
    CHECK(landings.speed > 0.0f);

    // A jump that is too low falls back in front of the cliff.
    World low(cliffMap());
    const auto f = low.body({40.0f, 64.0f, 0.0f}, Body{.velocity = {60.0f, 0.0f}});
    low.run(10);
    low.b(f).vz = 80.0f; // apex about 5 units
    low.run(60);
    CHECK(low.t(f).x < 64.0f - 3.9f);
    CHECK(low.t(f).z == 0.0f);
}

TEST_CASE("§8.2 row 4: walking under a bridge deck passes") {
    World w(bridgeMap());
    // In the river under the bridge, walking north across both deck edges.
    const auto e = w.body({100.0f, 100.0f, 0.0f}, Body{.velocity = {0.0f, -60.0f}});
    w.run(60);
    CHECK(w.t(e).y < 45.0f); // crossed y = 64 and y = 48
    CHECK(w.t(e).z == 0.0f);  // stayed on the river bed under the deck
    CHECK(w.b(e).onGround);
}

TEST_CASE("§8.2 row 5: walking off a cliff edge from above falls, or is held with block") {
    for (const LedgePolicy policy : {LedgePolicy::Fall, LedgePolicy::Block}) {
        World w(cliffMap());
        const auto e =
            w.body({90.0f, 64.0f, 16.0f}, Body{.velocity = {-60.0f, 0.0f}, .ledge = policy});
        w.run(60);
        if (policy == LedgePolicy::Fall) {
            CHECK(w.t(e).x < 40.0f);
            CHECK(w.t(e).z == 0.0f); // fell and landed below
        } else {
            CHECK(w.t(e).x > 64.0f + 3.9f);
            CHECK(w.t(e).x < 64.0f + 4.5f);
            CHECK(w.t(e).z == 16.0f); // held at the edge
        }
        CHECK(w.b(e).onGround);
    }
}

TEST_CASE("§8.2 row 6: two characters on different levels never collide") {
    World w(bridgeMap());
    // One crosses the bridge eastwards on the deck, the other walks west under it.
    const auto top = w.body({30.0f, 56.0f, 48.0f}, Body{.velocity = {60.0f, 0.0f}});
    const auto under = w.body({130.0f, 56.0f, 0.0f}, Body{.velocity = {-60.0f, 0.0f}});
    w.run(90);
    CHECK(w.t(top).x > 110.0f);
    CHECK(w.t(under).x < 70.0f);
    CHECK(w.t(top).z == 48.0f);
    CHECK(w.t(under).z == 0.0f);
    CHECK(w.t(top).y == doctest::Approx(56.0f)); // no sideways push either
    CHECK(w.t(under).y == doctest::Approx(56.0f));

    // On the same level they do collide.
    World same(world::TileMap({.size = {12, 8}}));
    const auto a = same.body({30.0f, 56.0f, 0.0f}, Body{.velocity = {60.0f, 0.0f}});
    const auto b = same.body({150.0f, 56.0f, 0.0f}, Body{.velocity = {-60.0f, 0.0f}});
    same.run(90);
    CHECK(same.t(a).x < same.t(b).x);
}

TEST_CASE("ramps carry bodies between levels without falling") {
    world::TileMap map({.size = {8, 8}});
    map.fillLevel({0, 0}, {8, 3}, 1);           // upper ground in the north three rows
    map.setShape({3, 3}, world::CellShape::RampN); // ramp at level 0 rising north
    World w(map);
    const auto e = w.body({56.0f, 120.0f, 0.0f}, Body{.velocity = {0.0f, -40.0f}});
    float last = 0.0f;
    bool monotonic = true;
    for (int i = 0; i < 120; ++i) {
        w.run(1);
        monotonic = monotonic && w.t(e).z >= last;
        last = w.t(e).z;
        CHECK(w.b(e).onGround);
    }
    CHECK(monotonic);
    CHECK(w.t(e).y < 45.0f);
    CHECK(w.t(e).z == 16.0f);

    // Down again: it stays on the ramp the whole way.
    w.b(e).velocity = {0.0f, 40.0f};
    for (int i = 0; i < 120; ++i) {
        w.run(1);
        CHECK(w.b(e).onGround);
    }
    CHECK(w.t(e).z == 0.0f);

    // The ramp's sides are walls: a body beside the ramp's top cannot walk onto it from below.
    const auto side = w.body({40.0f, 52.0f, 0.0f}, Body{.velocity = {60.0f, 0.0f}});
    w.run(30);
    CHECK(w.t(side).x < 48.0f);
    CHECK(w.t(side).z == 0.0f);
}

TEST_CASE("bridges join plateaus and keep their edges guarded") {
    World w(bridgeMap());
    // A block-policy walker crosses from the west plateau over the bridge to the east plateau:
    // the deck's ends are not ledges.
    const auto e =
        w.body({30.0f, 56.0f, 48.0f}, Body{.velocity = {60.0f, 0.0f}, .ledge = LedgePolicy::Block});
    w.run(150);
    CHECK(w.t(e).x > 150.0f);
    CHECK(w.t(e).z == 48.0f);
    CHECK(w.b(e).onGround);

    // On the deck, walking sideways: block holds at the deck's edge, fall drops into the river.
    for (const LedgePolicy policy : {LedgePolicy::Block, LedgePolicy::Fall}) {
        World d(bridgeMap());
        const auto b =
            d.body({100.0f, 56.0f, 48.0f}, Body{.velocity = {0.0f, 60.0f}, .ledge = policy});
        d.run(60);
        if (policy == LedgePolicy::Block) {
            CHECK(d.t(b).y < 64.0f - 3.9f);
            CHECK(d.t(b).z == 48.0f);
        } else {
            CHECK(d.t(b).y > 90.0f);
            CHECK(d.t(b).z == 0.0f);
        }
    }
}

TEST_CASE("stacked floors: the ground is the highest floor within step height") {
    const world::TileMap map = bridgeMap();
    CHECK(world::groundZ(map, {100.0f, 56.0f}, 52.0f) == 48.0f); // on the deck
    CHECK(world::groundZ(map, {100.0f, 56.0f}, 4.0f) == 0.0f); // under it
    CHECK(world::groundZ(map, {100.0f, 30.0f}, 52.0f) == 0.0f); // beside it: the river
    CHECK(world::groundZ(map, {20.0f, 30.0f}, 52.0f) == 48.0f); // the plateau
    CHECK_FALSE(world::groundZ(map, {-5.0f, 30.0f}, 100.0f)); // outside the map
    world::TileMap pit({.size = {4, 4}});
    pit.setLevel({1, 1}, world::kHole);
    CHECK_FALSE(world::groundZ(pit, {24.0f, 24.0f}, 100.0f));

    // Bodies on the deck stay on it; a body dropped from above lands on the deck, not the river.
    World w(map);
    const auto e = w.body({100.0f, 56.0f, 80.0f}, Body{.onGround = false});
    w.run(60);
    CHECK(w.t(e).z == 48.0f);
    CHECK(w.b(e).groundZ == 48.0f);
}

TEST_CASE("bridge clearance: jumps stop under the nearest deck and start freely above it") {
    const auto map = bridgeMap();
    World w(map);
    const auto e = w.body({100, 56, 0});
    CHECK(world::supportFloor(map, {100, 56, 47}) == 0);
    CHECK(world::supportFloor(map, {100, 56, 48}) == 1);
    CHECK(world::supportFloor(map, {-1, 56, 48}) == -1);
    CHECK_FALSE(world::ceilingZ(map, {100, 72, 0}, 4));
    CHECK_FALSE(world::ceilingZ(map, {-1, 56, 0}, 4));
    w.b(e).onGround = false;
    w.b(e).vz = 1800;
    w.run(1);
    CHECK(w.t(e).z == 40 - w.b(e).height);
    CHECK(w.b(e).vz == 0);
    w.run(60);
    CHECK(w.b(e).onGround);
    CHECK(w.t(e).z == 0);
    const auto upper = w.body({100, 56, 48});
    w.b(upper).onGround = false;
    w.b(upper).vz = 200;
    w.run(1);
    CHECK(w.t(upper).z > 48);
    world::TileMap stack({.size = {2, 2}, .floors = 3});
    stack.setLevel({0, 0}, 6, 1);
    stack.setLevel({0, 0}, 3, 2);
    CHECK(world::ceilingZ(stack, {4, 4, 0}, 4) == 40.f);
    CHECK(world::ceilingZ(stack, {4, 4, 48}, 4) == 88.f);
    CHECK(world::supportFloor(stack, {4, 4, 48}) == 2);
}
