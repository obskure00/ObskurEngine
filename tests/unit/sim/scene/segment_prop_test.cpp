#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <cmath>

using namespace obskur;
using namespace obskur::scene;

TEST_CASE("Segment props: the collider is the segment, solid from z up to z + height") {
    Scene scene;
    const entt::entity e = scene.spawn({40.0f, 72.0f, 0.0f});
    scene.registry().emplace<SegmentProp>(e, SegmentProp{.b = {48.0f, -24.0f}, .height = 16.0f});
    auto& physics = scene.physics();
    CHECK(physics.staticSegmentCount(segmentGroup(e)) == 1);
    // A ray going south at x = 64 meets the fence where x + 2y = 184: y = 60.
    const auto hit = physics.castRay({64.0f, 40.0f}, {64.0f, 80.0f}, 4.0f);
    REQUIRE(hit.has_value());
    CHECK(hit->point.x == doctest::Approx(64.0f));
    CHECK(hit->point.y == doctest::Approx(60.0f));
    // Above its height, and past its end, nothing.
    CHECK_FALSE(physics.castRay({64.0f, 40.0f}, {64.0f, 80.0f}, 20.0f).has_value());
    CHECK_FALSE(physics.castRay({100.0f, 20.0f}, {100.0f, 60.0f}, 4.0f).has_value());
    // A non-solid prop has none; destroying the prop removes it.
    const entt::entity ghost = scene.spawn({0.0f, 0.0f, 0.0f});
    scene.registry().emplace<SegmentProp>(ghost, SegmentProp{.solid = false});
    CHECK(physics.staticSegmentCount(segmentGroup(ghost)) == 0);
    scene.registry().destroy(e);
    CHECK(physics.staticSegmentCount(segmentGroup(e)) == 0);
    CHECK_FALSE(physics.castRay({64.0f, 40.0f}, {64.0f, 80.0f}, 4.0f).has_value());
}

TEST_CASE("Segment props: a body walking into the fence stops, and passes through a gap") {
    Scene scene;
    scene.setMap(world::TileMap({.size = {10, 10}}));
    // Fence pieces along x + 2y = 184 with a gap between (88, 48) and (104, 40).
    const entt::entity a = scene.spawn({40.0f, 72.0f, 0.0f});
    scene.registry().emplace<SegmentProp>(a, SegmentProp{.b = {48.0f, -24.0f}});
    const entt::entity b = scene.spawn({104.0f, 40.0f, 0.0f});
    scene.registry().emplace<SegmentProp>(b, SegmentProp{.b = {32.0f, -16.0f}});
    const auto walker = [&](glm::vec2 from) {
        const entt::entity e = scene.spawn({from, 0.0f});
        scene.registry().emplace<physics::Body>(e, physics::Body{.radius = 3.0f});
        return e;
    };
    const entt::entity blocked = walker({64.0f, 40.0f});
    const entt::entity through = walker({96.0f, 24.0f});
    bool crossed = false;
    for (int i = 0; i < 60; ++i) {
        for (const entt::entity e : {blocked, through}) {
            scene.registry().get<physics::Body>(e).velocity = {0.0f, 60.0f};
        }
        scene.step(1.0f / 60.0f);
        // Pushed south, the blocked walker slides along the fence (toward its west end) but
        // never crosses it while beside it.
        const auto& tb = scene.registry().get<Transform>(blocked);
        if (tb.x > 43.0f && tb.x < 85.0f && tb.x + 2.0f * tb.y > 184.0f) crossed = true;
    }
    CHECK_FALSE(crossed);
    const auto& tb = scene.registry().get<Transform>(blocked);
    CHECK(tb.x < 64.0f); // it slid west along the fence
    CHECK(tb.x + 2.0f * tb.y == doctest::Approx(184.0f - 3.0f * std::sqrt(5.0f)).epsilon(0.02));
    const auto& tt = scene.registry().get<Transform>(through);
    CHECK(tt.y > 60.0f); // walked south through the gap
}
