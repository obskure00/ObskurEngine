#pragma once

#include <glm/vec2.hpp>

#include <cstdint>

namespace obskur::physics {

// 1 world unit = 1 art pixel; Box2D treats 16 units as one metre (§4.1, §8.1).
inline constexpr float kLengthUnitsPerMeter = 16.0f;

// Owns the Box2D world for the xy plane. The height layer (§8) builds on this.
class PhysicsWorld {
public:
    PhysicsWorld();
    ~PhysicsWorld();

    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    void step(float dt, int subSteps = 4);

    // True while the Box2D world behind this object exists.
    [[nodiscard]] bool isValid() const;

    // World gravity in the xy plane, in world units per second squared. Always zero:
    // the engine applies gravity on z in its height layer (§8).
    [[nodiscard]] glm::vec2 gravity() const;

    // The length scale Box2D is running with (world units per metre). Box2D keeps this
    // process-wide; every PhysicsWorld sets it to kLengthUnitsPerMeter.
    [[nodiscard]] static float lengthUnitsPerMeter();

private:
    // Opaque copy of b2WorldId, so Box2D stays inside this module (§5.2).
    std::uint32_t worldId_ = 0;
};

} // namespace obskur::physics
