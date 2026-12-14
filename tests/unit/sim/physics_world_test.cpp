#include "sim/physics/physics_world.hpp"

#include <doctest/doctest.h>

#include <memory>

using obskur::physics::kLengthUnitsPerMeter;
using obskur::physics::PhysicsWorld;

TEST_CASE("PhysicsWorld creates a valid Box2D world") {
    const PhysicsWorld world;
    CHECK(world.isValid());
}

TEST_CASE("PhysicsWorld uses the engine unit scale of 16 world units per metre") {
    // 1 world unit is 1 art pixel; a 16-pixel tile is one metre (§4.1, §8.1).
    CHECK(kLengthUnitsPerMeter == doctest::Approx(16.0f));

    const PhysicsWorld world;
    CHECK(PhysicsWorld::lengthUnitsPerMeter() == doctest::Approx(kLengthUnitsPerMeter));
}

TEST_CASE("PhysicsWorld has no gravity in the xy plane") {
    // The game is top-down: gravity acts on z in the height layer, never on xy.
    const PhysicsWorld world;
    const glm::vec2 g = world.gravity();
    CHECK(g.x == doctest::Approx(0.0f));
    CHECK(g.y == doctest::Approx(0.0f));
}

TEST_CASE("PhysicsWorld stays valid while stepping at the fixed rate") {
    PhysicsWorld world;
    constexpr float kFixedDt = 1.0f / 60.0f;
    for (int i = 0; i < 120; ++i) {
        world.step(kFixedDt);
    }
    CHECK(world.isValid());
}

TEST_CASE("Several PhysicsWorlds can exist at once and be destroyed independently") {
    auto first = std::make_unique<PhysicsWorld>();
    const PhysicsWorld second;
    REQUIRE(first->isValid());
    REQUIRE(second.isValid());

    first.reset();
    CHECK(second.isValid());

    // A world created after another was destroyed is valid too (Box2D reuses the slot).
    const PhysicsWorld third;
    CHECK(third.isValid());
    CHECK(second.isValid());
}
