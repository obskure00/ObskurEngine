#include "sim/physics/physics_world.hpp"

#include <box2d/box2d.h>

#include <glm/common.hpp>

#include <algorithm>
#include <array>
#include <cmath>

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
    shape.enableSensorEvents = true; // triggers see the body (§8.4)
    if (desc.shape == FootprintShape::Circle) {
        const b2Circle circle{{0.0f, 0.0f}, desc.radius};
        b2CreateCircleShape(body, &shape, &circle);
    } else {
        const b2Polygon box = b2MakeBox(desc.halfExtents.x, desc.halfExtents.y);
        b2CreatePolygonShape(body, &shape, &box);
    }
#if OBSKUR_EDITOR
    ++topology_;
#endif
    ++bodies_;
    return b2StoreBodyId(body);
}

void PhysicsWorld::destroyBody(BodyHandle body) {
    if (!bodyValid(body)) return;
    bodyData_.destroy(data(body));
    b2DestroyBody(load(body));
#if OBSKUR_EDITOR
    ++topology_;
#endif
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

void PhysicsWorld::destroyStatic(const Chunk& c) {
    for (const ShapeHandle s : c.shapes) spans_.erase(s);
#if OBSKUR_EDITOR
    ++topology_;
#endif
    b2DestroyBody(load(c.body));
}

void PhysicsWorld::setTerrainChunk(glm::ivec2 chunk, std::span<const world::WallSegment> walls) {
    if (const auto it = chunks_.find(chunk); it != chunks_.end()) {
        destroyStatic(it->second);
        chunks_.erase(it);
    }
    if (walls.empty()) return;
    chunks_.emplace(chunk, makeStatic(walls));
}

void PhysicsWorld::setStaticSegments(std::uint32_t group,
                                     std::span<const world::WallSegment> segments) {
    if (const auto it = groups_.find(group); it != groups_.end()) {
        destroyStatic(it->second);
        groups_.erase(it);
    }
    if (segments.empty()) return;
    groups_.emplace(group, makeStatic(segments));
}

std::size_t PhysicsWorld::staticSegmentCount(std::uint32_t group) const {
    const auto it = groups_.find(group);
    return it == groups_.end() ? 0 : it->second.shapes.size();
}

PhysicsWorld::Chunk PhysicsWorld::makeStatic(std::span<const world::WallSegment> walls) {
    b2BodyDef def = b2DefaultBodyDef(); // static, at the origin: segments are in world units
#if OBSKUR_EDITOR
    ++topology_;
#endif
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
    return c;
}

void PhysicsWorld::clearTerrain() {
    for (auto& [key, c] : chunks_) destroyStatic(c);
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

namespace obskur::physics {

ShapeHandle PhysicsWorld::createSensor(const BodyDesc& desc) {
    b2BodyDef def = b2DefaultBodyDef();
    def.position = {desc.position.x, desc.position.y};
    const b2BodyId body = b2CreateBody(b2LoadWorldId(worldId_), &def);
    b2ShapeDef shape = b2DefaultShapeDef();
    shape.isSensor = true;
    shape.enableSensorEvents = true;
    b2ShapeId id;
    if (desc.shape == FootprintShape::Circle) {
        const b2Circle circle{{0.0f, 0.0f}, desc.radius};
        id = b2CreateCircleShape(body, &shape, &circle);
    } else {
        const b2Polygon box = b2MakeBox(desc.halfExtents.x, desc.halfExtents.y);
        id = b2CreatePolygonShape(body, &shape, &box);
    }
    const ShapeHandle h = b2StoreShapeId(id);
#if OBSKUR_EDITOR
    ++topology_;
#endif
    sensors_.emplace(h, desc.entity);
    return h;
}

void PhysicsWorld::destroySensor(ShapeHandle sensor) {
    const auto it = sensors_.find(sensor);
    if (it == sensors_.end()) return;
#if OBSKUR_EDITOR
    ++topology_;
#endif
    sensors_.erase(it);
    const b2ShapeId id = b2LoadShapeId(sensor);
    if (b2Shape_IsValid(id)) b2DestroyBody(b2Shape_GetBody(id));
}

std::size_t PhysicsWorld::sensorEventCount() const {
    const b2SensorEvents e = b2World_GetSensorEvents(b2LoadWorldId(worldId_));
    return static_cast<std::size_t>(e.beginCount) + static_cast<std::size_t>(e.endCount);
}

std::optional<PhysicsWorld::SensorEvent> PhysicsWorld::sensorEvent(std::size_t i) const {
    const b2SensorEvents e = b2World_GetSensorEvents(b2LoadWorldId(worldId_));
    const bool begin = i < static_cast<std::size_t>(e.beginCount);
    const b2ShapeId sensor =
        begin ? e.beginEvents[i].sensorShapeId
              : e.endEvents[i - static_cast<std::size_t>(e.beginCount)].sensorShapeId;
    const b2ShapeId visitor =
        begin ? e.beginEvents[i].visitorShapeId
              : e.endEvents[i - static_cast<std::size_t>(e.beginCount)].visitorShapeId;
    const auto s = sensors_.find(b2StoreShapeId(sensor));
    if (s == sensors_.end() || !b2Shape_IsValid(visitor)) return std::nullopt;
    const auto* data = static_cast<const BodyData*>(b2Body_GetUserData(b2Shape_GetBody(visitor)));
    if (data == nullptr) return std::nullopt;
    return SensorEvent{s->second, data->entity, begin};
}

std::optional<std::uint32_t> PhysicsWorld::entityOfShape(std::uint64_t shape) const {
    const b2ShapeId id = b2LoadShapeId(shape);
    const auto* data = static_cast<const BodyData*>(b2Body_GetUserData(b2Shape_GetBody(id)));
    if (data == nullptr) return std::nullopt;
    return data->entity;
}

bool PhysicsWorld::solidIn(std::uint64_t shape, float zMin, float zMax) const {
    const b2ShapeId id = b2LoadShapeId(shape);
    if (b2Shape_IsSensor(id)) return false;
    const auto* data = static_cast<const BodyData*>(b2Body_GetUserData(b2Shape_GetBody(id)));
    if (data != nullptr) {
        return data->height.z < zMax && zMin < data->height.z + data->height.height;
    }
    const auto it = spans_.find(shape);
    if (it == spans_.end()) return true; // no span: solid at every height
    return it->second.bottom < zMax && zMin < it->second.top;
}

struct QueryAccess {
    struct Cast {
        const PhysicsWorld* world;
        float zMin;
        float zMax;
        std::optional<std::uint64_t> best;
        PhysicsWorld::Hit hit;
        std::optional<std::uint32_t> ignore = std::nullopt;
    };
    // Keeps the closest hit that passes the z filter: returning the fraction clips the cast.
    static float onCast(b2ShapeId shape, b2Pos point, b2Vec2 normal, float fraction, void* ctx) {
        auto& c = *static_cast<Cast*>(ctx);
        const std::uint64_t id = b2StoreShapeId(shape);
        if (!c.world->solidIn(id, c.zMin, c.zMax)) return -1.0f; // ignore, continue
        if (c.ignore && c.world->entityOfShape(id) == c.ignore) return -1.0f;
        if (c.best && fraction >= c.hit.fraction) return c.hit.fraction;
        c.best = id;
        c.hit.point = posToGlm(point);
        c.hit.normal = toGlm(normal);
        c.hit.fraction = fraction;
        return fraction;
    }
    struct Clearance {
        const PhysicsWorld* world;
        float zMin;
        float zMax;
        std::optional<std::uint32_t> ignore;
        bool blocked = false;
    };
    static bool checkClearance(b2ShapeId shape, void* ctx) {
        auto& c = *static_cast<Clearance*>(ctx);
        const auto id = b2StoreShapeId(shape);
        if (!c.world->solidIn(id, c.zMin, c.zMax) ||
            (c.ignore && c.world->entityOfShape(id) == c.ignore))
            return true;
        c.blocked = true;
        return false;
    }
    struct Overlap {
        const PhysicsWorld* world;
        float zMin;
        float zMax;
        std::vector<std::uint32_t> entities;
    };
    static bool onOverlap(b2ShapeId shape, void* ctx) {
        auto& o = *static_cast<Overlap*>(ctx);
        const std::uint64_t id = b2StoreShapeId(shape);
        if (!o.world->solidIn(id, o.zMin, o.zMax)) return true;
        if (const auto e = o.world->entityOfShape(id)) o.entities.push_back(*e);
        return true;
    }
    static std::optional<PhysicsWorld::Hit> finish(Cast& c) {
        if (!c.best) return std::nullopt;
        c.hit.entity = c.world->entityOfShape(*c.best);
        return c.hit;
    }
};

std::optional<PhysicsWorld::Hit> PhysicsWorld::castRay(glm::vec2 from, glm::vec2 to,
                                                       float z) const {
    QueryAccess::Cast c{this, z, std::nextafter(z, 1.0e30f), std::nullopt, {}};
    const b2Pos origin = {from.x, from.y};
    b2World_CastRay(b2LoadWorldId(worldId_), origin, {to.x - from.x, to.y - from.y},
                    b2DefaultQueryFilter(), &QueryAccess::onCast, &c);
    return QueryAccess::finish(c);
}

std::optional<PhysicsWorld::Hit>
PhysicsWorld::castCircle(glm::vec2 from, glm::vec2 to, float radius, float zMin, float zMax,
                         std::optional<std::uint32_t> ignore) const {
    QueryAccess::Cast c{this, zMin, zMax, std::nullopt, {}, ignore};
    const b2Vec2 centre{0.0f, 0.0f};
    const b2ShapeProxy proxy = b2MakeProxy(&centre, 1, radius);
    const b2Pos origin = {from.x, from.y};
    b2World_CastShape(b2LoadWorldId(worldId_), origin, &proxy, {to.x - from.x, to.y - from.y},
                      b2DefaultQueryFilter(), &QueryAccess::onCast, &c);
    return QueryAccess::finish(c);
}

bool PhysicsWorld::blockedCircle(glm::vec2 c, float radius, float zMin, float zMax,
                                 std::optional<std::uint32_t> ignore) const {
    QueryAccess::Clearance q{this, zMin, zMax, ignore};
    const b2Vec2 centre{0.0f, 0.0f};
    const b2ShapeProxy proxy = b2MakeProxy(&centre, 1, radius);
    const b2Pos origin = {c.x, c.y};
    b2World_OverlapShape(b2LoadWorldId(worldId_), origin, &proxy, b2DefaultQueryFilter(),
                         &QueryAccess::checkClearance, &q);
    return q.blocked;
}

std::vector<std::uint32_t> PhysicsWorld::overlapCircle(glm::vec2 c, float radius, float zMin,
                                                       float zMax) const {
    QueryAccess::Overlap o{this, zMin, zMax, {}};
    const b2Vec2 centre{0.0f, 0.0f};
    const b2ShapeProxy proxy = b2MakeProxy(&centre, 1, radius);
    const b2Pos origin = {c.x, c.y};
    b2World_OverlapShape(b2LoadWorldId(worldId_), origin, &proxy, b2DefaultQueryFilter(),
                         &QueryAccess::onOverlap, &o);
    std::sort(o.entities.begin(), o.entities.end());
    o.entities.erase(std::unique(o.entities.begin(), o.entities.end()), o.entities.end());
    return o.entities;
}

std::vector<std::uint32_t> PhysicsWorld::overlapPolygon(std::span<const glm::vec2> points,
                                                        float zMin, float zMax) const {
    if (points.empty()) return {};
    // Box2D proxies are relative to an origin: the first point.
    const glm::vec2 o = points.front();
    std::array<b2Vec2, B2_MAX_POLYGON_VERTICES> local{};
    const std::size_t n = std::min<std::size_t>(points.size(), local.size());
    for (std::size_t i = 0; i < n; ++i) local[i] = {points[i].x - o.x, points[i].y - o.y};
    QueryAccess::Overlap q{this, zMin, zMax, {}};
    const b2ShapeProxy proxy = b2MakeProxy(local.data(), static_cast<int>(n), 0.0f);
    const b2Pos origin = {o.x, o.y};
    b2World_OverlapShape(b2LoadWorldId(worldId_), origin, &proxy, b2DefaultQueryFilter(),
                         &QueryAccess::onOverlap, &q);
    std::sort(q.entities.begin(), q.entities.end());
    q.entities.erase(std::unique(q.entities.begin(), q.entities.end()), q.entities.end());
    return q.entities;
}

PhysicsWorld::DebugShape PhysicsWorld::debugShape(std::uint64_t shape) const {
    const b2ShapeId id = b2LoadShapeId(shape);
    const b2BodyId body = b2Shape_GetBody(id);
    const glm::vec2 origin = posToGlm(b2Body_GetPosition(body)); // rotation is locked
    DebugShape d;
    switch (b2Shape_GetType(id)) {
    case b2_segmentShape: {
        const b2Segment seg = b2Shape_GetSegment(id);
        d.a = origin + toGlm(seg.point1);
        d.b = origin + toGlm(seg.point2);
        break;
    }
    case b2_circleShape: {
        const b2Circle c = b2Shape_GetCircle(id);
        d.centre = origin + toGlm(c.center);
        d.radius = c.radius;
        break;
    }
    case b2_polygonShape: {
        const b2Polygon poly = b2Shape_GetPolygon(id);
        glm::vec2 lo = toGlm(poly.vertices[0]), hi = lo;
        for (int i = 1; i < poly.count; ++i) {
            lo = glm::min(lo, toGlm(poly.vertices[i]));
            hi = glm::max(hi, toGlm(poly.vertices[i]));
        }
        d.footprint = FootprintShape::Box;
        d.centre = origin + (lo + hi) * 0.5f;
        d.halfExtents = (hi - lo) * 0.5f;
        break;
    }
    default:
        break;
    }
    if (const auto s = sensors_.find(shape); s != sensors_.end()) {
        d.kind = DebugShape::Kind::Sensor;
        d.entity = s->second;
    } else if (const auto* data = static_cast<const BodyData*>(b2Body_GetUserData(body))) {
        d.kind = DebugShape::Kind::Body;
        d.entity = data->entity;
        d.bottom = data->height.z;
        d.top = data->height.z + data->height.height;
    } else if (const auto w = spans_.find(shape); w != spans_.end()) {
        d.bottom = w->second.bottom;
        d.top = w->second.top;
        d.ledge = w->second.ledge;
    }
    return d;
}

void PhysicsWorld::debugShapes(glm::vec2 min, glm::vec2 max, std::vector<DebugShape>& out) const {
    struct Ctx {
        const PhysicsWorld* world;
        std::vector<DebugShape>* out;
    } ctx{this, &out};
    const b2AABB box{{min.x, min.y}, {max.x, max.y}};
    const auto onShape = [](b2ShapeId shape, void* c) {
        auto& x = *static_cast<Ctx*>(c);
        x.out->push_back(x.world->debugShape(b2StoreShapeId(shape)));
        return true;
    };
    b2World_OverlapAABB(b2LoadWorldId(worldId_), b2Pos_zero, box, b2DefaultQueryFilter(), onShape,
                        &ctx);
}

} // namespace obskur::physics

#if OBSKUR_EDITOR
namespace obskur::physics {
std::function<bool()> PhysicsWorld::checkpoint(std::span<const BodyHandle> handles) {
    if (handles.size() != bodies_) return {};
    const auto world = b2LoadWorldId(worldId_);
    int n = b2World_GetSnapshot(world, nullptr, 0);
    if (n <= 0) return {};
    std::vector<std::uint8_t> image(static_cast<std::size_t>(n));
    if (b2World_GetSnapshot(world, image.data(), n) != n) return {};
    // Box2D clears user data on restore. The pool owns these addresses and a topology
    // change invalidates this checkpoint before any address can be dereferenced.
    struct Link {
        BodyHandle handle;
        BodyData* address;
        BodyData saved;
    };
    std::vector<Link> links;
    for (auto h : handles) {
        if (!bodyValid(h) || !data(h)) return {};
        links.push_back({h, data(h), *data(h)});
    }
    return [this, revision = topology_, image = std::move(image), links = std::move(links)] {
        if (revision != topology_) return false;
        if (!b2World_RestoreFromSnapshot(b2LoadWorldId(worldId_), image.data(), int(image.size())))
            return false;
        for (auto& link : links) {
            *link.address = link.saved;
            b2Body_SetUserData(load(link.handle), link.address);
        }
        return true;
    };
}
} // namespace obskur::physics
#endif
