#include "sim/scene/scene.hpp"

#include "sim/physics/body.hpp"
#include "sim/world/terrain_walls.hpp"

namespace obskur::scene {

Scene::Scene(SceneDesc desc) : rng_(desc.seed), input_(input::defaultBindings()) {
    registerCoreComponents();
    registerComponent<physics::Body>();
    registry_.on_construct<Transform>().connect<&Scene::onTransformConstruct>(*this);
    registry_.on_construct<physics::Body>().connect<&Scene::onBodyConstruct>(*this);
    registry_.on_destroy<physics::Body>().connect<&Scene::onBodyDestroy>(*this);
    systems_.add(Phase::Physics, "physics", [this](SystemContext& ctx) { stepPhysics(ctx.dt); });
}

Scene::~Scene() {
    registry_.on_construct<Transform>().disconnect(this);
    registry_.on_construct<physics::Body>().disconnect(this);
    registry_.on_destroy<physics::Body>().disconnect(this);
}

void Scene::onBodyConstruct(entt::registry& registry, entt::entity e) {
    const Transform& t = registry.get_or_emplace<Transform>(e);
    physics::Body& b = registry.get<physics::Body>(e);
    b.handle = physics_.createBody({.position = {t.x, t.y},
                                    .shape = b.shape,
                                    .radius = b.radius,
                                    .halfExtents = b.halfExtents,
                                    .dynamic = b.dynamic,
                                    .entity = static_cast<std::uint32_t>(entt::to_integral(e)),
                                    .height = {t.z, b.height, b.stepUp, b.onGround, b.ledge}});
}

void Scene::onBodyDestroy(entt::registry& registry, entt::entity e) {
    physics_.destroyBody(registry.get<physics::Body>(e).handle);
}

void Scene::stepPhysics(float dt) {
    // 1. Gameplay's velocities and the bodies' vertical state go to Box2D; the pre-solve rule
    //    reads the latter (§8.2).
    for (auto [e, t, b] : registry_.view<const Transform, physics::Body>().each()) {
        if (b.dynamic) physics_.setVelocity(b.handle, b.velocity);
        physics_.setHeight(b.handle, {t.z, b.height, b.stepUp, b.onGround, b.ledge});
    }
    // 2. Box2D moves the bodies in xy; its move events write Transform.x/y.
    physics_.step(dt);
    physics_.forEachMove([this](std::uint32_t id, glm::vec2 p) {
        const auto e = static_cast<entt::entity>(id);
        if (!registry_.valid(e)) return;
        if (auto* t = registry_.try_get<Transform>(e)) {
            t->x = p.x;
            t->y = p.y;
        }
    });
    // 3. The vertical solver (§8.3) writes Transform.z.
    for (auto [e, t, b] : registry_.view<Transform, physics::Body>().each()) {
        if (!b.dynamic) continue;
        solveVertical(e, t, b, dt);
    }
}

void Scene::solveVertical(entt::entity e, Transform& t, physics::Body& b, float dt) {
    // Ground: the highest floor surface under the foot point at or below z + stepUp (§8.3, §10.6).
    // Over a hole there is none, and the body falls.
    const std::optional<float> ground = world::groundZ(map_, {t.x, t.y}, t.z + b.stepUp);
    b.groundZ = ground.value_or(-world::kUnboundedZ);

    if (b.onGround && b.vz > 0.0f) b.onGround = false; // take-off: a jump
    if (b.onGround) {
        // Step up onto the ground, or step down onto it (ramps, stairs, small steps) when it is
        // within stepUp below; otherwise the body has walked off a ledge.
        if (ground && *ground >= t.z - b.stepUp) {
            t.z = *ground;
            b.vz = 0.0f;
            return;
        }
        b.onGround = false;
    }
    b.vz -= physics::kGravityZ * dt;
    t.z += b.vz * dt;
    if (b.vz <= 0.0f && ground && t.z <= *ground) {
        events_.enqueue(physics::Landed{static_cast<std::uint32_t>(entt::to_integral(e)), -b.vz});
        t.z = *ground;
        b.vz = 0.0f;
        b.onGround = true;
    }
    if (t.z < -world::kUnboundedZ) t.z = -world::kUnboundedZ; // fell out of the world
}

void Scene::setMap(world::TileMap map) {
    map_ = std::move(map);
    physics_.clearTerrain();
    const glm::ivec2 chunks = map_.chunkCount();
    for (int y = 0; y < chunks.y; ++y) {
        for (int x = 0; x < chunks.x; ++x) rebuildChunkWalls({x, y});
    }
}

void Scene::rebuildChunkWalls(glm::ivec2 chunk) {
    const std::vector<world::WallSegment> walls = world::buildChunkWalls(map_, chunk);
    physics_.setTerrainChunk(chunk, walls);
}

void Scene::mapCellChanged(glm::ivec2 cell) {
    if (!map_.contains(cell)) return;
    // The cell's east and south edges belong to its chunk; its west and north edges to the
    // chunks of its west and north neighbours.
    const glm::ivec2 own = map_.chunkOf(cell);
    rebuildChunkWalls(own);
    for (const glm::ivec2 n : {cell - glm::ivec2{1, 0}, cell - glm::ivec2{0, 1}}) {
        if (map_.contains(n) && map_.chunkOf(n) != own) rebuildChunkWalls(map_.chunkOf(n));
    }
}

void Scene::onTransformConstruct(entt::registry& registry, entt::entity e) {
    const Transform& t = registry.get<Transform>(e);
    registry.emplace_or_replace<PreviousTransform>(e, t.x, t.y, t.z);
}

entt::entity Scene::spawn(glm::vec3 pos) {
    const entt::entity e = registry_.create();
    registry_.emplace<Transform>(e, pos.x, pos.y, pos.z);
    return e;
}

void Scene::destroyLater(entt::entity e) {
    if (!registry_.valid(e)) return;
    registry_.emplace_or_replace<PendingDestroy>(e);
}

std::size_t Scene::flushDestroyed() {
    auto view = registry_.view<PendingDestroy>();
    const std::size_t count = view.size();
    if (count != 0) registry_.destroy(view.begin(), view.end());
    return count;
}

void Scene::teleport(entt::entity e, glm::vec3 pos) {
    registry_.emplace_or_replace<Transform>(e, pos.x, pos.y, pos.z);
    registry_.emplace_or_replace<PreviousTransform>(e, pos.x, pos.y, pos.z);
    if (const auto* b = registry_.try_get<physics::Body>(e)) {
        physics_.setPosition(b->handle, {pos.x, pos.y});
    }
}

void Scene::step(float dt) {
    for (auto [e, t, prev] : registry_.view<const Transform, PreviousTransform>().each()) {
        prev = {t.x, t.y, t.z};
    }
    SystemContext ctx{*this, registry_, events_, rng_, input_, dt, steps_, Phase::Input};
    for (std::size_t p = 0; p < kPhaseCount; ++p) {
        systems_.runPhase(static_cast<Phase>(p), ctx);
        events_.update();
        flushDestroyed();
    }
    ++steps_;
}

} // namespace obskur::scene
