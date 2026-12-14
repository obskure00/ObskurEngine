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
// and handed to Box2D before it steps. vz, height, stepUp, onGround and groundZ belong to the
// height layer (§8.2, §8.3, roadmap M3.6).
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
    BodyHandle handle = 0; // set by the scene; never written by game code
};
OBSKUR_COMPONENT(Body, shape, radius, halfExtents, dynamic, velocity, vz, height, stepUp, onGround,
                 groundZ)

} // namespace obskur::physics
