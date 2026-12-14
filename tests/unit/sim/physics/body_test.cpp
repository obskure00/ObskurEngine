#include "sim/physics/body.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_walls.hpp"

#include <doctest/doctest.h>

using namespace obskur;
using physics::Body;
using scene::Scene;
using scene::Transform;

namespace {

constexpr float kDt = 1.0f / 60.0f;

void run(Scene& s, int steps) {
    for (int i = 0; i < steps; ++i) s.step(kDt);
}

} // namespace

TEST_CASE("bodies are created and destroyed with the component") {
    Scene s;
    const auto e = s.spawn({20.0f, 30.0f, 0.0f});
    auto& reg = s.registry();
    reg.emplace<Body>(e);
    const physics::BodyHandle h = reg.get<Body>(e).handle;
    CHECK(h != 0);
    CHECK(s.physics().bodyValid(h));
    CHECK(s.physics().bodyCount() == 1u);
    CHECK(s.physics().position(h) == glm::vec2{20.0f, 30.0f});

    reg.remove<Body>(e);
    CHECK_FALSE(s.physics().bodyValid(h));
    CHECK(s.physics().bodyCount() == 0u);

    reg.emplace<Body>(e);
    const physics::BodyHandle h2 = reg.get<Body>(e).handle;
    s.destroyLater(e);
    s.flushDestroyed();
    CHECK_FALSE(s.physics().bodyValid(h2));
    CHECK(s.physics().bodyCount() == 0u);
}

TEST_CASE("Transform follows Box2D through move events") {
    Scene s;
    const auto e = s.spawn({100.0f, 100.0f, 0.0f});
    s.registry().emplace<Body>(e, Body{.velocity = {60.0f, -30.0f}});
    run(s, 60); // one second
    const Transform& t = s.registry().get<Transform>(e);
    CHECK(t.x == doctest::Approx(160.0f).epsilon(0.001));
    CHECK(t.y == doctest::Approx(70.0f).epsilon(0.001));
    CHECK(t.x == s.physics().position(s.registry().get<Body>(e).handle).x);
    // The previous transform holds the position one step earlier.
    CHECK(s.registry().get<scene::PreviousTransform>(e).x ==
          doctest::Approx(159.0f).epsilon(0.001));

    // Teleporting moves the Box2D body too.
    s.teleport(e, {10.0f, 10.0f, 0.0f});
    CHECK(s.physics().position(s.registry().get<Body>(e).handle) == glm::vec2{10.0f, 10.0f});
}

TEST_CASE("terrain walls stop bodies where the height grid changes") {
    Scene s;
    world::TileMap map({.size = {8, 8}});
    map.fillLevel({4, 0}, {4, 8}, 1); // a cliff along x = 64
    s.setMap(map);
    CHECK(s.physics().terrainChunkCount() == 1u);
    // 4 boundary sides plus the cliff (merged into one segment).
    CHECK(s.physics().terrainSegmentCount({0, 0}) == 5u);
    CHECK(s.physics().zSpanCount() == 5u);

    const auto e = s.spawn({32.0f, 64.0f, 0.0f});
    s.registry().emplace<Body>(e, Body{.radius = 4.0f, .velocity = {60.0f, 0.0f}});
    run(s, 60);
    // Without the height rules (M3.6) every wall blocks: the body stops at the cliff.
    const float x = s.registry().get<Transform>(e).x;
    CHECK(x < 64.0f - 3.9f);
    CHECK(x > 64.0f - 4.5f);

    // The map boundary holds bodies inside the map.
    s.registry().get<Body>(e).velocity = {-120.0f, 0.0f};
    run(s, 60);
    CHECK(s.registry().get<Transform>(e).x == doctest::Approx(4.0f).epsilon(0.02));
}

TEST_CASE("chunk rebuilds replace their shapes") {
    Scene s;
    s.setMap(world::TileMap({.size = {40, 8}, .chunkSize = 32}));
    CHECK(s.physics().terrainChunkCount() == 2u);
    const std::size_t before0 = s.physics().terrainSegmentCount({0, 0});
    const std::size_t before1 = s.physics().terrainSegmentCount({1, 0});
    const std::size_t spans = s.physics().zSpanCount();

    // A raised cell in chunk 1 whose west edge belongs to chunk 0.
    s.mapForEdit().setLevel({32, 4}, 1);
    s.mapCellChanged({32, 4});
    CHECK(s.physics().terrainSegmentCount({0, 0}) == before0 + 1); // its west wall
    CHECK(s.physics().terrainSegmentCount({1, 0}) == before1 + 3); // east, north and south walls
    CHECK(s.physics().zSpanCount() == spans + 4);

    s.mapForEdit().setLevel({32, 4}, 0);
    s.mapCellChanged({32, 4});
    CHECK(s.physics().terrainSegmentCount({0, 0}) == before0);
    CHECK(s.physics().terrainSegmentCount({1, 0}) == before1);
    CHECK(s.physics().zSpanCount() == spans); // the old shapes left the side table

    // A body walking into a new wall is stopped; after removal it passes.
    s.mapForEdit().setLevel({10, 4}, 2);
    s.mapCellChanged({10, 4});
    const auto e = s.spawn({120.0f, 72.0f, 0.0f});
    s.registry().emplace<Body>(e, Body{.velocity = {60.0f, 0.0f}});
    run(s, 30);
    CHECK(s.registry().get<Transform>(e).x < 160.0f - 3.9f);
    s.mapForEdit().setLevel({10, 4}, 0);
    s.mapCellChanged({10, 4});
    run(s, 60);
    CHECK(s.registry().get<Transform>(e).x > 180.0f);
}
