#include "sim/scene/scene.hpp"
#include "core/profile.hpp"

#include "sim/anim/animator.hpp"
#include "sim/anim/graph.hpp"
#include "sim/anim/saddle.hpp"

#include "core/projection.hpp"
#include "sim/fx/wind.hpp"
#include "sim/particles/particles.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/atmosphere.hpp"
#include "sim/scene/audio_source.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/shadow.hpp"
#include "sim/world/terrain_walls.hpp"

#include <glm/geometric.hpp>

#include <cmath>

namespace obskur::scene {

void registerEngineTypes() {
    registerCoreComponents();
    anim::registerAnimComponents();
    registerComponent<physics::Body>();
    registerComponent<physics::Trigger>();
    registerComponent<PlayerControl>();
    registerLightComponents();
    registerAudioComponents();
    registerAtmosphereComponents();
    registerParticleComponents();
    fx::registerFxComponents();
    registerShadowComponents();
    registerEnum<physics::FootprintShape>(
        "FootprintShape",
        {{"Circle", physics::FootprintShape::Circle}, {"Box", physics::FootprintShape::Box}});
    registerEnum<physics::LedgePolicy>("LedgePolicy", {{"Fall", physics::LedgePolicy::Fall},
                                                       {"Block", physics::LedgePolicy::Block}});
    registerEnum<Facing>("Facing", {{"South", Facing::South},
                                    {"West", Facing::West},
                                    {"East", Facing::East},
                                    {"North", Facing::North}});
}

namespace {
void detachRider(entt::registry& reg, entt::entity actor) {
    if (auto* layers = reg.try_get<SpriteLayers>(actor)) layers->remove("saddle");
}
} // namespace

Scene::Scene(SceneDesc desc) : rng_(desc.seed), input_(input::defaultBindings()) {
    registerEngineTypes();
    registry_.on_destroy<anim::Saddle>().connect<&detachRider>();
    registry_.on_construct<Transform>().connect<&Scene::onTransformConstruct>(*this);
    registry_.on_construct<physics::Body>().connect<&Scene::onBodyConstruct>(*this);
    registry_.on_construct<SegmentProp>().connect<&Scene::onSegmentConstruct>(*this);
    registry_.on_destroy<SegmentProp>().connect<&Scene::onSegmentDestroy>(*this);
    registry_.on_destroy<physics::Body>().connect<&Scene::onBodyDestroy>(*this);
    registry_.on_construct<physics::Trigger>().connect<&Scene::onTriggerConstruct>(*this);
    registry_.on_destroy<physics::Trigger>().connect<&Scene::onTriggerDestroy>(*this);
    systems_.add(Phase::Physics, "physics", [this](SystemContext& ctx) { stepPhysics(ctx.dt); });
    systems_.add(Phase::Animation, "animation", &anim::animate);
    systems_.add(Phase::Fx, "particles", [this](SystemContext& ctx) {
        stepParticles(*this, ctx.dt, double(ctx.step) * double(ctx.dt));
    });
    systems_.add(Phase::Camera, "camera", [this](SystemContext& ctx) { stepCamera(ctx.dt); });
}

Scene::~Scene() {
    registry_.on_destroy<anim::Saddle>().disconnect<&detachRider>();
    registry_.on_construct<Transform>().disconnect(this);
    registry_.on_construct<physics::Body>().disconnect(this);
    registry_.on_destroy<physics::Body>().disconnect(this);
    registry_.on_construct<physics::Trigger>().disconnect(this);
    registry_.on_destroy<physics::Trigger>().disconnect(this);
    registry_.on_construct<SegmentProp>().disconnect(this);
    registry_.on_destroy<SegmentProp>().disconnect(this);
}

void Scene::onSegmentConstruct(entt::registry& registry, entt::entity e) {
    const SegmentProp& s = registry.get<SegmentProp>(e);
    if (!s.solid) return;
    const Transform& t = registry.get_or_emplace<Transform>(e);
    const world::WallSegment wall{.a = {t.x, t.y},
                                  .b = glm::vec2(t.x, t.y) + s.b,
                                  .zBottom = t.z,
                                  .zTop = t.z + s.height,
                                  .ledge = false};
    physics_.setStaticSegments(segmentGroup(e), std::span(&wall, 1));
}

void Scene::onSegmentDestroy(entt::registry&, entt::entity e) {
    physics_.setStaticSegments(segmentGroup(e), {});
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
    const auto id = static_cast<std::uint32_t>(entt::to_integral(e));
    std::erase_if(triggerPairs_, [id](const auto& p) { return p.first.second == id; });
}

void Scene::onTriggerConstruct(entt::registry& registry, entt::entity e) {
    const Transform& t = registry.get_or_emplace<Transform>(e);
    physics::Trigger& tr = registry.get<physics::Trigger>(e);
    tr.handle = physics_.createSensor({.position = {t.x, t.y},
                                       .shape = tr.shape,
                                       .radius = tr.radius,
                                       .halfExtents = tr.halfExtents,
                                       .dynamic = false,
                                       .entity = static_cast<std::uint32_t>(entt::to_integral(e))});
}

void Scene::onTriggerDestroy(entt::registry& registry, entt::entity e) {
    physics_.destroySensor(registry.get<physics::Trigger>(e).handle);
    const auto id = static_cast<std::uint32_t>(entt::to_integral(e));
    std::erase_if(triggerPairs_, [id](const auto& p) { return p.first.first == id; });
}

void Scene::updateTriggers() {
    // xy overlaps begin and end with Box2D's sensor events (§8.4)...
    physics_.forEachSensorEvent([this](std::uint32_t trigger, std::uint32_t visitor, bool begin) {
        const auto key = std::make_pair(trigger, visitor);
        if (begin) {
            triggerPairs_.try_emplace(key, false);
            return;
        }
        const auto it = triggerPairs_.find(key);
        if (it == triggerPairs_.end()) return;
        if (it->second) events_.enqueue(physics::TriggerExit{trigger, visitor});
        triggerPairs_.erase(it);
    });
    // ...and a body in the footprint is inside while its extent overlaps the trigger's span.
    for (auto& [key, inside] : triggerPairs_) {
        const auto te = static_cast<entt::entity>(key.first);
        const auto ve = static_cast<entt::entity>(key.second);
        const auto* tt = registry_.try_get<Transform>(te);
        const auto* tr = registry_.try_get<physics::Trigger>(te);
        const auto* vt = registry_.try_get<Transform>(ve);
        const auto* vb = registry_.try_get<physics::Body>(ve);
        if (tt == nullptr || tr == nullptr || vt == nullptr || vb == nullptr) continue;
        const bool now = vt->z < tt->z + tr->top && tt->z + tr->bottom < vt->z + vb->height;
        if (now == inside) continue;
        inside = now;
        if (now) {
            events_.enqueue(physics::TriggerEnter{key.first, key.second});
        } else {
            events_.enqueue(physics::TriggerExit{key.first, key.second});
        }
    }
}

void Scene::stepPhysics(float dt) {
    // 1. Gameplay's velocities and the bodies' vertical state go to Box2D; the pre-solve rule
    //    reads the latter (§8.2).
    for (auto [e, t, b] : registry_.view<const Transform, physics::Body>().each()) {
        // Animation follows physics. Consume its committed displacement once,
        // without changing steering velocity or carrying blocked travel forward.
        auto velocity = b.velocity;
        if (auto* graph = registry_.try_get<anim::GraphPlayer>(e)) {
            if (const auto travel = graph->takeMotion(); travel && dt > 0) {
                velocity = *travel / dt;
                if (!std::isfinite(glm::dot(velocity, velocity))) velocity = {};
            }
        }
        if (b.dynamic) physics_.setVelocity(b.handle, velocity);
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
    // 4. Triggers compare the new heights with their spans.
    updateTriggers();
}

void Scene::physicsDebugShapes(glm::vec2 min, glm::vec2 max,
                               std::vector<physics::PhysicsWorld::DebugShape>& out) const {
    const std::size_t first = out.size();
    physics_.debugShapes(min, max, out);
    for (std::size_t i = first; i < out.size(); ++i) {
        auto& d = out[i];
        if (d.kind != physics::PhysicsWorld::DebugShape::Kind::Sensor) continue;
        const auto e = static_cast<entt::entity>(d.entity);
        const auto* t = registry_.try_get<Transform>(e);
        const auto* tr = registry_.try_get<physics::Trigger>(e);
        if (t == nullptr || tr == nullptr) continue;
        d.bottom = t->z + tr->bottom;
        d.top = t->z + tr->top;
        const auto it = triggerPairs_.lower_bound({d.entity, 0});
        for (auto j = it; j != triggerPairs_.end() && j->first.first == d.entity; ++j) {
            d.active = d.active || j->second;
        }
    }
}

void Scene::follow(entt::entity e, FollowDesc desc) {
    const Transform* t = registry_.try_get<Transform>(e);
    if (t == nullptr) return;
    camera_.follow(e, project({t->x, t->y, t->z}), desc);
}

void Scene::stepCamera(float dt) {
    camera_.stepShake(dt);
    const std::optional<entt::entity> target = camera_.target();
    if (!target) return;
    const Transform* t = registry_.try_get<Transform>(*target);
    if (t == nullptr) {
        camera_.stopFollowing(); // the target is gone: the camera stays where it is
        return;
    }
    const glm::vec2 now = project({t->x, t->y, t->z});
    glm::vec2 velocity{0.0f, 0.0f};
    if (const auto* prev = registry_.try_get<PreviousTransform>(*target); prev && dt > 0.0f) {
        velocity = (now - project({prev->x, prev->y, prev->z})) / dt;
    }
    camera_.update(now, velocity, dt);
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
    const float oldZ = t.z;
    t.z += b.vz * dt;
    if (b.vz > 0) {
        const auto ceiling = world::ceilingZ(map_, {t.x, t.y, oldZ}, b.stepUp);
        if (ceiling && t.z + b.height > *ceiling) {
            t.z = std::max(oldZ, *ceiling - b.height);
            b.vz = 0;
        }
    }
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
    if (camera_.target() == e) camera_.jumpTo(project(pos) + camera_.desc().offset);
}

void Scene::setZones(std::vector<Zone> zones) {
    zones_ = std::move(zones);
    updateZones();
}

void Scene::updateZones() {
    if (!zones_.empty()) zoned_ = scene::zonedEnvironment(environment_, zones_, zoneFocus());
}

glm::vec2 Scene::zoneFocus() const {
    if (const auto e = camera_.target(); e && registry_.valid(*e)) {
        if (const auto* t = registry_.try_get<Transform>(*e)) return {t->x, t->y};
    }
    // The ground point under the view's centre: sx = x − y, sy = (x + y) / 2.
    const glm::vec2 c = viewCentre();
    return {c.y + c.x * 0.5f, c.y - c.x * 0.5f};
}

void Scene::step(float dt) {
    for (auto [e, t, prev] : registry_.view<const Transform, PreviousTransform>().each()) {
        prev = {t.x, t.y, t.z};
    }
    camera_.beginStep();
    advanceDay(environment_, double(dt)); // the world clock (M7.3) is simulation state
    updateZones();
    SystemContext ctx{*this, registry_, events_, rng_, input_, dt, steps_, Phase::Input};
    for (std::size_t p = 0; p < kPhaseCount; ++p) {
        const auto phase = static_cast<Phase>(p);
        OBSKUR_NAMED_ZONE(phaseZone, phaseName(phase).data());
        systems_.runPhase(phase, ctx);
        events_.update();
        flushDestroyed();
    }
    tweens_.step(registry_, dt);
    ++steps_;
}

} // namespace obskur::scene
