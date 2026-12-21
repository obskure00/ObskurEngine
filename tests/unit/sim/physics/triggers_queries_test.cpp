// Triggers and queries in 3D (ARCHITECTURE.md §8.4; roadmap M3.7): sensor overlaps become
// TriggerEnter/TriggerExit only when the body's height overlaps the trigger's span, and ray,
// shape-cast and overlap queries see only what is solid at the asked height.

#include "sim/physics/body.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <vector>

using namespace obskur;
using physics::Body;
using physics::Trigger;
using physics::TriggerEnter;
using physics::TriggerExit;
using scene::Scene;
using scene::Transform;

namespace {

constexpr float kDt = 1.0f / 60.0f;

struct Log {
    std::vector<TriggerEnter> enters;
    std::vector<TriggerExit> exits;
    void enter(const TriggerEnter& e) { enters.push_back(e); }
    void exit(const TriggerExit& e) { exits.push_back(e); }
};

struct World {
    Scene scene;
    Log log;

    explicit World(world::TileMap map) {
        scene.setMap(std::move(map));
        scene.events().sink<TriggerEnter>().connect<&Log::enter>(log);
        scene.events().sink<TriggerExit>().connect<&Log::exit>(log);
    }
    entt::entity body(glm::vec3 pos, Body b = {}) {
        const auto e = scene.spawn(pos);
        b.groundZ = pos.z;
        scene.registry().emplace<Body>(e, b);
        return e;
    }
    // A 16 × 16 pressure plate, 4 units deep, on the floor at pos.
    entt::entity plate(glm::vec3 pos) {
        const auto e = scene.spawn(pos);
        scene.registry().emplace<Trigger>(e, Trigger{.bottom = 0.0f, .top = 4.0f});
        return e;
    }
    void run(int steps) {
        for (int i = 0; i < steps; ++i) scene.step(kDt);
    }
    Transform& t(entt::entity e) { return scene.registry().get<Transform>(e); }
    Body& b(entt::entity e) { return scene.registry().get<Body>(e); }
};

std::uint32_t id(entt::entity e) {
    return static_cast<std::uint32_t>(entt::to_integral(e));
}

world::TileMap flatMap() {
    return world::TileMap({.size = {8, 8}});
}

// West half at level 0, east half (x ≥ 64) one level up: a cliff along x = 64.
world::TileMap cliffMap() {
    world::TileMap map({.size = {8, 8}});
    map.fillLevel({4, 0}, {4, 8}, 1);
    return map;
}

} // namespace

TEST_CASE("walking over a pressure plate enters and leaves it") {
    World w(flatMap());
    const auto plate = w.plate({64.0f, 32.0f, 0.0f});
    const auto hero = w.body({32.0f, 32.0f, 0.0f}, Body{.velocity = {60.0f, 0.0f}});
    w.run(30); // x ≈ 62: on the plate
    REQUIRE(w.log.enters.size() == 1);
    CHECK(w.log.enters[0].trigger == id(plate));
    CHECK(w.log.enters[0].visitor == id(hero));
    CHECK(w.log.exits.empty());
    w.run(30); // x ≈ 92: past it
    REQUIRE(w.log.exits.size() == 1);
    CHECK(w.log.exits[0].trigger == id(plate));
    CHECK(w.log.exits[0].visitor == id(hero));
    CHECK(w.log.enters.size() == 1);
}

TEST_CASE("a jump over a pressure plate does not trigger it") {
    World w(flatMap());
    w.plate({64.0f, 32.0f, 0.0f});
    // Over the plate's footprint (x ∈ [52, 76]) between t = 0.1 s and 0.3 s, when the jump is
    // 13 to 21 units up; it lands near x = 104.
    const auto hero = w.body({40.0f, 32.0f, 0.0f}, Body{.velocity = {120.0f, 0.0f}, .vz = 160.0f});
    float peak = 0.0f;
    for (int i = 0; i < 45; ++i) {
        w.run(1);
        peak = std::max(peak, w.t(hero).z);
    }
    CHECK(peak > 15.0f);
    CHECK(w.b(hero).onGround);
    CHECK(w.t(hero).x > 90.0f);
    CHECK(w.log.enters.empty());
    CHECK(w.log.exits.empty());
}

TEST_CASE("jumping from a plate leaves it; landing on it enters again") {
    World w(flatMap());
    w.plate({64.0f, 32.0f, 0.0f});
    const auto hero = w.body({64.0f, 32.0f, 0.0f}, Body{.vz = 160.0f});
    w.run(1); // 2.6 units up after the first step: still inside the 4-unit span
    CHECK(w.log.enters.size() == 1);
    w.run(2); // 7.3 units up: out of it, though still over the plate's footprint
    CHECK(w.log.exits.size() == 1);
    w.run(60); // lands
    CHECK(w.b(hero).onGround);
    CHECK(w.log.enters.size() == 2);
    CHECK(w.log.exits.size() == 1);
}

TEST_CASE("destroying a visitor or trigger drops its pairs without an exit") {
    World w(flatMap());
    const auto plate = w.plate({64.0f, 32.0f, 0.0f});
    const auto a = w.body({64.0f, 24.0f, 0.0f});
    const auto b = w.body({64.0f, 40.0f, 0.0f});
    w.run(2);
    CHECK(w.log.enters.size() == 2);
    w.scene.registry().destroy(a);
    w.run(2);
    w.scene.registry().destroy(plate);
    w.run(2);
    CHECK(w.log.exits.empty());
    CHECK(w.scene.physics().sensorCount() == 0);
    CHECK(w.scene.registry().valid(b));
}

TEST_CASE("ray casts see only what is solid at their height") {
    World w(cliffMap());
    auto& physics = w.scene.physics();
    // The cliff face along x = 64 spans z ∈ [0, 16).
    const auto low = physics.castRay({32.0f, 96.0f}, {96.0f, 96.0f}, 8.0f);
    REQUIRE(low);
    CHECK(low->point.x == doctest::Approx(64.0f));
    CHECK(low->normal.x == doctest::Approx(-1.0f));
    CHECK_FALSE(low->entity);
    CHECK_FALSE(physics.castRay({32.0f, 96.0f}, {96.0f, 96.0f}, 20.0f));

    // A body standing on the plateau is solid over [16, 40).
    const auto e = w.body({96.0f, 32.0f, 16.0f});
    w.run(1);
    const auto chest = physics.castRay({72.0f, 32.0f}, {120.0f, 32.0f}, 30.0f);
    REQUIRE(chest);
    CHECK(chest->entity == id(e));
    CHECK(chest->point.x == doctest::Approx(92.0f).epsilon(0.01));
    CHECK_FALSE(physics.castRay({72.0f, 32.0f}, {120.0f, 32.0f}, 44.0f)); // over its head
    CHECK_FALSE(physics.castRay({72.0f, 32.0f}, {120.0f, 32.0f}, 10.0f)); // below its feet
}

TEST_CASE("circle casts and overlaps respect height") {
    World w(cliffMap());
    auto& physics = w.scene.physics();
    const auto hit = physics.castCircle({32.0f, 96.0f}, {100.0f, 96.0f}, 4.0f, 0.0f, 10.0f);
    REQUIRE(hit);
    CHECK(hit->point.x == doctest::Approx(64.0f).epsilon(0.01));
    CHECK_FALSE(physics.castCircle({32.0f, 96.0f}, {100.0f, 96.0f}, 4.0f, 20.0f, 30.0f));

    const auto upper = w.body({96.0f, 32.0f, 16.0f});
    const auto lower = w.body({32.0f, 32.0f, 0.0f});
    w.run(1);
    // Ignoring the originating body must still report later hits, even
    // when the next shape is unowned terrain.
    const auto fromBody = physics.castCircle({32, 32}, {120, 32}, 4, 0, 10, id(lower));
    REQUIRE(fromBody);
    CHECK_FALSE(fromBody->entity);
    CHECK(fromBody->point.x == doctest::Approx(64.f).epsilon(0.01));
    const auto next = physics.castCircle({32, 32}, {120, 32}, 4, 20, 22, id(lower));
    REQUIRE(next);
    CHECK(next->entity == id(upper));
    CHECK_FALSE(physics.castCircle({70, 32}, {120, 32}, 4, 20, 22, id(upper)));
    // A body on the plateau is not under a sweep at ground level, and the other way round.
    CHECK(physics.overlapCircle({96.0f, 32.0f}, 8.0f, 0.0f, 10.0f).empty());
    CHECK(physics.overlapCircle({96.0f, 32.0f}, 8.0f, 20.0f, 30.0f) ==
          std::vector<std::uint32_t>{id(upper)});
    CHECK(physics.overlapCircle({32.0f, 32.0f}, 8.0f, 0.0f, 10.0f) ==
          std::vector<std::uint32_t>{id(lower)});
    CHECK(physics.overlapCircle({32.0f, 32.0f}, 8.0f, 30.0f, 40.0f).empty());
    // Triggers are never hit by queries.
    w.plate({32.0f, 96.0f, 0.0f});
    CHECK(physics.overlapCircle({32.0f, 96.0f}, 8.0f, 0.0f, 10.0f).empty());
    CHECK_FALSE(physics.castRay({16.0f, 96.0f}, {48.0f, 96.0f}, 2.0f));
}

TEST_CASE("mount clearance: ignore only the owner, include walls, filter heights and sensors") {
    World w(cliffMap());
    const auto actor = w.body({32, 32, 0});
    w.plate({32, 32, 0});
    auto& physics = w.scene.physics();
    CHECK(physics.blockedCircle({32, 32}, 4, 0, 22));
    CHECK_FALSE(physics.blockedCircle({32, 32}, 4, 0, 22, id(actor)));
    CHECK_FALSE(physics.blockedCircle({32, 32}, 4, 24, 26));
    CHECK(physics.blockedCircle({64, 32}, 5, 0, 22, id(actor)));
    CHECK_FALSE(physics.blockedCircle({64, 32}, 5, 18, 30, id(actor)));
    w.body({38, 32, 0});
    CHECK(physics.blockedCircle({32, 32}, 4, 0, 22, id(actor)));
}
