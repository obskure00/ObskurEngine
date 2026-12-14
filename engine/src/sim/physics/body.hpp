#pragma once

#include "sim/physics/physics_world.hpp"
#include "sim/scene/reflect.hpp"

#include <glm/vec2.hpp>

namespace obskur::physics {

// A physics body on an entity (ARCHITECTURE.md §8.1). The footprint is a circle or box in xy
// around the foot point; Box2D moves it in xy, and its moves write Transform.x/y. Adding the
// component to an entity with a Transform creates the Box2D body there (an EnTT construct
// signal); removing it or destroying the entity destroys the body.
//
// velocity is the desired xy velocity in world units per second, written by gameplay each step
// and handed to Box2D before it steps. The height layer (§8.2, §8.3) uses the rest: the body is
// solid over [z, z + height) above its foot (Transform.z); it walks up and down steps of at most
// stepUp; vz is its vertical speed (set it positive while onGround to jump); groundZ is the
// ground under its foot after the last step; ledge says whether it walks off floor edges.
struct Body {
    FootprintShape shape = FootprintShape::Circle;
    float radius = 4.0f;
    glm::vec2 halfExtents{4.0f, 4.0f};
    bool dynamic = true;
    glm::vec2 velocity{0.0f, 0.0f};
    float vz = 0.0f;
    float height = 24.0f;
    float stepUp = 4.0f;
    bool onGround = true;
    float groundZ = 0.0f;
    LedgePolicy ledge = LedgePolicy::Fall;
    BodyHandle handle = 0; // set by the scene; never written by game code
};
OBSKUR_COMPONENT(Body, shape, radius, halfExtents, dynamic, velocity, vz, height, stepUp, onGround,
                 groundZ, ledge)

// A trigger volume on an entity (ARCHITECTURE.md §8.4): a static Box2D sensor with the given
// footprint around Transform.x/y, solid in height over [Transform.z + bottom, Transform.z + top).
// A body is inside while its footprint overlaps the sensor in xy and its extent [z, z + height)
// overlaps that span; the scene emits TriggerEnter and TriggerExit when that changes. Triggers
// are placed where they are created and do not move.
struct Trigger {
    FootprintShape shape = FootprintShape::Box;
    float radius = 8.0f;
    glm::vec2 halfExtents{8.0f, 8.0f};
    float bottom = 0.0f;
    float top = 4.0f;
    ShapeHandle handle = 0; // set by the scene; never written by game code
};
OBSKUR_COMPONENT(Trigger, shape, radius, halfExtents, bottom, top)

// Emitted when a body comes inside a trigger, or leaves it (§7.4 physics events). Pairs that
// end because either entity was destroyed are dropped without a TriggerExit.
struct TriggerEnter {
    std::uint32_t trigger = 0;
    std::uint32_t visitor = 0;
};
struct TriggerExit {
    std::uint32_t trigger = 0;
    std::uint32_t visitor = 0;
};

// Gravity on z in world units per second squared (§8.3). A take-off speed of 160 jumps about
// 21 units, over a one-level (16) ledge.
inline constexpr float kGravityZ = 600.0f;

// Emitted when a body lands (§7.4 physics events); speed is the downward speed at impact.
struct Landed {
    std::uint32_t entity = 0;
    float speed = 0.0f;
};

} // namespace obskur::physics
