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

} // namespace

bool blocks(const BodyHeight& body, const ZSpan& span) {
    const bool solid = span.top > body.z + body.stepUp && span.bottom < body.z + body.height;
    const bool guarded = span.ledge && body.ledge == LedgePolicy::Block && body.onGround &&
                         span.top - span.bottom > body.stepUp && body.z >= span.top - body.stepUp;
    return solid || guarded;
}

bool overlaps(const BodyHeight& a, const BodyHeight& b) {
    return a.z < b.z + b.height && b.z < a.z + a.height;
}

// Box2D's callbacks, with the engine's types.
struct PreSolveAccess {
    static void preSolve(b2ShapeId a, b2ShapeId b, b2Manifold* manifold, void* context) {
        const auto* self = static_cast<const PhysicsWorld*>(context);
        if (!self->allows(b2StoreShapeId(a), b2StoreShapeId(b))) manifold->pointCount = 0;
    }
    static bool preContinuous(b2ShapeId a, b2ShapeId b, b2Pos, b2Vec2, void* context) {
        const auto* self = static_cast<const PhysicsWorld*>(context);
        return self->allows(b2StoreShapeId(a), b2StoreShapeId(b));
    }
};

PhysicsWorld::BodyData* PhysicsWorld::data(BodyHandle body) {
    return static_cast<BodyData*>(b2Body_GetUserData(load(body)));
}

bool PhysicsWorld::allows(std::uint64_t shapeA, std::uint64_t shapeB) const {
    const b2ShapeId a = b2LoadShapeId(shapeA);
    const b2ShapeId b = b2LoadShapeId(shapeB);
    const auto* da = static_cast<const BodyData*>(b2Body_GetUserData(b2Shape_GetBody(a)));
    const auto* db = static_cast<const BodyData*>(b2Body_GetUserData(b2Shape_GetBody(b)));
    if (da != nullptr && db != nullptr) return overlaps(da->height, db->height);
    // A body against static geometry: read the shape's span from the side table. The table is
    // only changed between steps, so reading it here is thread-safe.
    const BodyData* body = da != nullptr ? da : db;
    const std::uint64_t other = da != nullptr ? shapeB : shapeA;
    if (body == nullptr) return true;
    const auto it = spans_.find(other);
    if (it == spans_.end()) return true; // no span: solid at every height
    return blocks(body->height, it->second);
}

PhysicsWorld::PhysicsWorld() {
    b2SetLengthUnitsPerMeter(kLengthUnitsPerMeter);
    b2WorldDef def = b2DefaultWorldDef();
    def.gravity = {0.0f, 0.0f}; // top-down: gravity acts on z in the engine's height layer
    worldId_ = b2StoreWorldId(b2CreateWorld(&def));
    // Box2D recycles the manifold of a contact whose shapes barely moved relative to each other,
    // and then skips the pre-solve callback. The height rule changes with z alone (a body
    // jumping in place against a cliff), so every contact must be re-evaluated every step.
    b2World_SetContactRecycleDistance(b2LoadWorldId(worldId_), 0.0f);
    b2World_SetPreSolveCallback(b2LoadWorldId(worldId_), &PreSolveAccess::preSolve,
                                &PreSolveAccess::preContinuous, this);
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
    def.userData = bodyData_.create(BodyData{desc.entity, desc.height});
    const b2BodyId body = b2CreateBody(b2LoadWorldId(worldId_), &def);

    b2ShapeDef shape = b2DefaultShapeDef();
    shape.material.friction = 0.0f; // slide along walls
    shape.enablePreSolveEvents = true; // the height rule (§8.2)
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
    bodyData_.destroy(data(body));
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

void PhysicsWorld::setHeight(BodyHandle body, const BodyHeight& height) {
    data(body)->height = height;
}

BodyHeight PhysicsWorld::height(BodyHandle body) const {
    return data(body)->height;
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
    return {static_cast<const BodyData*>(e.userData)->entity, posToGlm(e.transform.p)};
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
        spans_.emplace(id, ZSpan{w.zBottom, w.zTop, w.ledge});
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
