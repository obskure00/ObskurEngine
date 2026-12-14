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

} // namespace obskur::physics
