#include "sim/physics/physics_world.hpp"

#include <box2d/box2d.h>

namespace obskur::physics {

PhysicsWorld::PhysicsWorld() {
    b2SetLengthUnitsPerMeter(kLengthUnitsPerMeter);
    b2WorldDef def = b2DefaultWorldDef();
    def.gravity = {0.0f, 0.0f}; // top-down: gravity acts on z in the engine's height layer
    worldId_ = b2StoreWorldId(b2CreateWorld(&def));
}

PhysicsWorld::~PhysicsWorld() {
    b2DestroyWorld(b2LoadWorldId(worldId_));
}

void PhysicsWorld::step(float dt, int subSteps) {
    b2World_Step(b2LoadWorldId(worldId_), dt, subSteps);
}

bool PhysicsWorld::isValid() const {
    return b2World_IsValid(b2LoadWorldId(worldId_));
}

glm::vec2 PhysicsWorld::gravity() const {
    const b2Vec2 g = b2World_GetGravity(b2LoadWorldId(worldId_));
    return {g.x, g.y};
}

float PhysicsWorld::lengthUnitsPerMeter() {
    return b2GetLengthUnitsPerMeter();
}

} // namespace obskur::physics
