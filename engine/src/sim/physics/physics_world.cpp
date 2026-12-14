#include "sim/physics/physics_world.hpp"

#include <box2d/box2d.h>

namespace obskur::physics {

namespace {

b2BodyId load(BodyHandle h) {
    return b2LoadBodyId(h);
}

glm::vec2 toGlm(b2Vec2 v) {
    return {v.x, v.y};
}

template <class P>
glm::vec2 posToGlm(P p) { // b2Pos is float or double depending on Box2D's build
    return {static_cast<float>(p.x), static_cast<float>(p.y)};
}

void* entityData(std::uint32_t entity) {
    return reinterpret_cast<void*>(static_cast<std::uintptr_t>(entity) + 1u);
}

std::uint32_t entityOf(void* data) {
    return static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(data) - 1u);
}

} // namespace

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
    return toGlm(b2World_GetGravity(b2LoadWorldId(worldId_)));
}

float PhysicsWorld::lengthUnitsPerMeter() {
    return b2GetLengthUnitsPerMeter();
}

BodyHandle PhysicsWorld::createBody(const BodyDesc& desc) {
    b2BodyDef def = b2DefaultBodyDef();
    def.type = desc.dynamic ? b2_dynamicBody : b2_staticBody;
    def.position = {desc.position.x, desc.position.y};
    def.motionLocks.angularZ = true;
    def.userData = entityData(desc.entity);
    const b2BodyId body = b2CreateBody(b2LoadWorldId(worldId_), &def);

    b2ShapeDef shape = b2DefaultShapeDef();
    shape.material.friction = 0.0f; // slide along walls
    if (desc.shape == FootprintShape::Circle) {
        const b2Circle circle{{0.0f, 0.0f}, desc.radius};
        b2CreateCircleShape(body, &shape, &circle);
    } else {
        const b2Polygon box = b2MakeBox(desc.halfExtents.x, desc.halfExtents.y);
        b2CreatePolygonShape(body, &shape, &box);
    }
    ++bodies_;
    return b2StoreBodyId(body);
}

void PhysicsWorld::destroyBody(BodyHandle body) {
    if (!bodyValid(body)) return;
    b2DestroyBody(load(body));
    --bodies_;
}

bool PhysicsWorld::bodyValid(BodyHandle body) const {
    return body != 0 && b2Body_IsValid(load(body));
}

void PhysicsWorld::setVelocity(BodyHandle body, glm::vec2 v) {
    b2Body_SetLinearVelocity(load(body), {v.x, v.y});
}

glm::vec2 PhysicsWorld::velocity(BodyHandle body) const {
    return toGlm(b2Body_GetLinearVelocity(load(body)));
}

void PhysicsWorld::setPosition(BodyHandle body, glm::vec2 p) {
    const b2BodyId id = load(body);
    b2Body_SetTransform(id, {p.x, p.y}, b2Body_GetRotation(id));
}

glm::vec2 PhysicsWorld::position(BodyHandle body) const {
    return posToGlm(b2Body_GetPosition(load(body)));
}

std::size_t PhysicsWorld::moveCount() const {
    return static_cast<std::size_t>(b2World_GetBodyEvents(b2LoadWorldId(worldId_)).moveCount);
}

PhysicsWorld::Move PhysicsWorld::move(std::size_t i) const {
    const b2BodyEvents events = b2World_GetBodyEvents(b2LoadWorldId(worldId_));
    const b2BodyMoveEvent& e = events.moveEvents[i];
    return {entityOf(e.userData), posToGlm(e.transform.p)};
}

std::vector<PhysicsWorld::Move> PhysicsWorld::moves() const {
    std::vector<Move> out;
    forEachMove([&out](std::uint32_t entity, glm::vec2 p) { out.push_back({entity, p}); });
    return out;
}

void PhysicsWorld::setTerrainChunk(glm::ivec2 chunk, std::span<const world::WallSegment> walls) {
    if (const auto it = chunks_.find(chunk); it != chunks_.end()) {
        for (const ShapeHandle s : it->second.shapes) spans_.erase(s);
        b2DestroyBody(load(it->second.body));
        chunks_.erase(it);
    }
    if (walls.empty()) return;
    b2BodyDef def = b2DefaultBodyDef(); // static, at the origin: segments are in world units
    Chunk c;
    const b2BodyId body = b2CreateBody(b2LoadWorldId(worldId_), &def);
    c.body = b2StoreBodyId(body);
    b2ShapeDef shape = b2DefaultShapeDef();
    shape.material.friction = 0.0f;
    // Two-sided segments rather than chains: chain segments collide from one side only, and a
    // terrain wall must stop bodies on both its low and its high side (§8.2 ledge policies).
    for (const world::WallSegment& w : walls) {
        const b2Segment segment{{w.a.x, w.a.y}, {w.b.x, w.b.y}};
        const ShapeHandle id = b2StoreShapeId(b2CreateSegmentShape(body, &shape, &segment));
        c.shapes.push_back(id);
        spans_.emplace(id, ZSpan{w.zBottom, w.zTop});
    }
    chunks_.emplace(chunk, std::move(c));
}

void PhysicsWorld::clearTerrain() {
    for (auto& [key, c] : chunks_) {
        for (const ShapeHandle s : c.shapes) spans_.erase(s);
        b2DestroyBody(load(c.body));
    }
    chunks_.clear();
}

std::size_t PhysicsWorld::terrainSegmentCount(glm::ivec2 chunk) const {
    const auto it = chunks_.find(chunk);
    return it == chunks_.end() ? 0 : it->second.shapes.size();
}

std::optional<ZSpan> PhysicsWorld::zSpan(ShapeHandle shape) const {
    const auto it = spans_.find(shape);
    if (it == spans_.end()) return std::nullopt;
    return it->second;
}

} // namespace obskur::physics
