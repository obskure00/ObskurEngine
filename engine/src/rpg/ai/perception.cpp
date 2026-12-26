#include "rpg/ai/perception.hpp"

#include "rpg/abilities/abilities.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/combat/hitboxes.hpp"
#include "rpg/combat/hostility.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_geometry.hpp"
#include "sim/world/tile_map.hpp"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace obskur::rpg {

namespace {

constexpr float kSightStep = 4.0f; // world units between line-of-sight samples
constexpr float kCombatNoise = 96.0f;

float cross2(glm::vec2 a, glm::vec2 b) {
    return a.x * b.y - a.y * b.x;
}

// Where along p0 → p1 (0..1) it crosses q0 → q1, if it does.
std::optional<float> crossing(glm::vec2 p0, glm::vec2 p1, glm::vec2 q0, glm::vec2 q1) {
    const glm::vec2 r = p1 - p0;
    const glm::vec2 s = q1 - q0;
    const float denom = cross2(r, s);
    if (std::fabs(denom) < 1.0e-6f) return std::nullopt;
    const glm::vec2 qp = q0 - p0;
    const float t = cross2(qp, s) / denom;
    const float u = cross2(qp, r) / denom;
    if (t < 0.0f || t > 1.0f || u < 0.0f || u > 1.0f) return std::nullopt;
    return t;
}

glm::vec3 positionOf(const entt::registry& reg, entt::entity e) {
    const auto& t = reg.get<scene::Transform>(e);
    return {t.x, t.y, t.z};
}

float heightOf(const entt::registry& reg, entt::entity e) {
    const auto* b = reg.try_get<physics::Body>(e);
    return b != nullptr ? b->height : 24.0f;
}

const std::string& factionOf(const entt::registry& reg, entt::entity e) {
    static const std::string none;
    const auto* f = reg.try_get<Faction>(e);
    return f != nullptr ? f->id : none;
}

} // namespace

bool lineOfSight(const world::TileMap& map, std::span<const world::WallSegment> colliders,
                 glm::vec3 from, glm::vec3 to) {
    const glm::vec2 a{from};
    const glm::vec2 b{to};
    const float len = glm::length(b - a);
    const float T = static_cast<float>(map.tileSize());
    const float deck = world::deckThickness(map);
    const int samples = static_cast<int>(std::ceil(len / kSightStep));
    for (int i = 1; i < samples; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(samples);
        const glm::vec2 p = a + (b - a) * t;
        const float z = from.z + (to.z - from.z) * t;
        const glm::ivec2 cell{static_cast<int>(std::floor(p.x / T)),
                              static_cast<int>(std::floor(p.y / T))};
        if (!map.contains(cell)) continue;
        for (int f = 0; f < map.floorCount(); ++f) {
            const auto s = world::surfaceZ(map, cell, p, f);
            if (!s) continue;
            if (f == 0 ? z < *s - 0.01f : (z < *s && z > *s - deck)) return false;
        }
    }
    for (const world::WallSegment& w : colliders) {
        const auto t = crossing(a, b, w.a, w.b);
        if (!t) continue;
        const float z = from.z + (to.z - from.z) * *t;
        if (z >= w.zBottom && z < w.zTop) return false;
    }
    return true;
}

void registerPerceptionTypes() {
    scene::registerComponent<Perception>();
    scene::registerComponent<Footsteps>();
}

PerceptionSystem::PerceptionSystem(scene::Scene& scene,
                                   std::shared_ptr<const FactionTable> factions)
    : scene_(&scene), factions_(std::move(factions)) {
    registerPerceptionTypes();
    scene.events().sink<Noise>().connect<&PerceptionSystem::onNoise>(*this);
    scene.events().sink<Hit>().connect<&PerceptionSystem::onHit>(*this);
    scene.systems().add(scene::Phase::PostPhysics, "footsteps",
                        [this](scene::SystemContext& ctx) { footsteps(ctx); });
    scene.systems().add(scene::Phase::Ai, "perception",
                        [this](scene::SystemContext& ctx) { update(ctx); });
}

PerceptionSystem::~PerceptionSystem() {
    scene_->events().sink<Noise>().disconnect<&PerceptionSystem::onNoise>(*this);
    scene_->events().sink<Hit>().disconnect<&PerceptionSystem::onHit>(*this);
    scene_->systems().remove("footsteps");
    scene_->systems().remove("perception");
}

void PerceptionSystem::onHit(const Hit& hit) {
    const auto& reg = scene_->registry();
    if (!reg.valid(hit.target) || !reg.all_of<scene::Transform>(hit.target)) return;
    noises_.push_back(
        Noise{positionOf(reg, hit.target), kCombatNoise, hit.attacker, std::string("combat")});
}

bool PerceptionSystem::friendly(entt::entity a, entt::entity b) const {
    const auto& reg = scene_->registry();
    if (temporarilyHostile(reg, a, b)) return false;
    const std::string& fa = factionOf(reg, a);
    const std::string& fb = factionOf(reg, b);
    if (factions_) return factions_->relation(fa, fb) == Relation::Friendly;
    return !fa.empty() && fa == fb;
}

bool PerceptionSystem::hostile(entt::entity a, entt::entity b) const {
    const auto& reg = scene_->registry();
    if (!reg.all_of<Faction>(b)) return false; // only actors with a faction are enemies
    if (temporarilyHostile(reg, a, b)) return true;
    const std::string& fa = factionOf(reg, a);
    const std::string& fb = factionOf(reg, b);
    if (factions_) return factions_->relation(fa, fb) == Relation::Hostile;
    return fa != fb;
}

void PerceptionSystem::footsteps(scene::SystemContext& ctx) {
    auto view = ctx.registry.view<Footsteps, physics::Body, scene::Transform>();
    for (const auto [e, f, body, t] : view.each()) {
        if (!body.onGround || glm::length(body.velocity) < 10.0f) {
            f.timer = 0.0f;
            continue;
        }
        f.timer -= ctx.dt;
        if (f.timer > 0.0f) continue;
        f.timer = f.interval;
        ctx.events.enqueue(Noise{{t.x, t.y, t.z}, f.radius, e, std::string("footstep")});
    }
}

bool PerceptionSystem::canSee(entt::entity a, entt::entity b) const {
    const auto& reg = scene_->registry();
    const auto* p = reg.try_get<Perception>(a);
    if (p == nullptr || !reg.all_of<scene::Transform>(b) || a == b) return false;
    const glm::vec3 pos = positionOf(reg, a);
    const glm::vec3 other = positionOf(reg, b);
    const glm::vec2 rel = glm::vec2(other) - glm::vec2(pos);
    const float d = glm::length(rel);
    if (d > p->sightRange) return false;
    if (d > p->closeRange) {
        const float half = p->sightAngle * 0.5f * std::numbers::pi_v<float> / 180.0f;
        if (glm::dot(rel / d, p->facing) < std::cos(half)) return false;
    }
    const glm::vec3 eye = pos + glm::vec3{0.0f, 0.0f, p->eyeHeight};
    const float h = heightOf(reg, b);
    const world::TileMap& map = scene_->map();
    return lineOfSight(map, colliders_, eye, other + glm::vec3{0.0f, 0.0f, h * 0.8f}) ||
           lineOfSight(map, colliders_, eye, other + glm::vec3{0.0f, 0.0f, h * 0.4f});
}

void PerceptionSystem::update(scene::SystemContext& ctx) {
    auto& reg = ctx.registry;
    std::vector<Noise> noises;
    noises.swap(noises_);
    std::vector<entt::entity> candidates;
    for (const auto [e, f, t] : reg.view<Faction, scene::Transform>().each()) {
        // A projectile borrows its owner's faction for damage filtering. It
        // must not steal the shooter's place as the nearest hostile actor.
        if (!reg.any_of<Dead, Projectile>(e)) candidates.push_back(e);
    }
    std::vector<std::pair<entt::entity, entt::entity>> spotted; // perceiver, target

    for (const auto [e, p, t] : reg.view<Perception, scene::Transform>().each()) {
        p.heard = false;
        p.noiseSource = entt::null;
        if (reg.all_of<Dead>(e)) {
            p.target = entt::null;
            p.sees = false;
            continue;
        }
        const glm::vec3 pos{t.x, t.y, t.z};
        if (const auto* body = reg.try_get<physics::Body>(e);
            body != nullptr && glm::length(body->velocity) > 1.0f) {
            p.facing = glm::normalize(body->velocity);
        }

        // A held target can be remembered but never tracked through cover.
        // Release immediately on destruction or a faction change, and on
        // the tick memory expires if it is still out of sight.
        const auto current = p.target;
        const bool hold = p.holdTarget && reg.valid(current) && current != e &&
                          reg.all_of<Faction, scene::Transform>(current) &&
                          !reg.any_of<Dead, Projectile>(current) && hostile(e, current) &&
                          (p.sinceSeen + ctx.dt <= p.memory || canSee(e, current));
        entt::entity best = entt::null;
        float bestD = 0.0f;
        for (const entt::entity c : candidates) {
            if ((hold && c != current) || c == e || !hostile(e, c) || !canSee(e, c)) continue;
            const float d = glm::length(glm::vec2(positionOf(reg, c)) - glm::vec2(pos));
            if (best == entt::null || d < bestD) {
                best = c;
                bestD = d;
            }
        }
        if (best != entt::null) {
            if (p.target != best || !p.sees) {
                ctx.events.enqueue(Spotted{e, best});
                spotted.emplace_back(e, best);
            }
            p.target = best;
            p.sees = true;
            p.alerted = false;
            p.hasLastKnown = true;
            p.lastKnown = positionOf(reg, best);
            p.sinceSeen = 0.0f;
        } else {
            if (p.sees) ctx.events.enqueue(LostSight{e, p.target});
            p.sees = false;
            if (p.target != entt::null) {
                p.sinceSeen += ctx.dt;
                if (!reg.valid(p.target) || reg.all_of<Dead>(p.target) || !hostile(e, p.target) ||
                    p.sinceSeen > p.memory) {
                    p.target = entt::null;
                    p.alerted = false;
                }
            }
        }

        // Hearing: the nearest noise in range.
        float nearest = 0.0f;
        for (const Noise& n : noises) {
            if (n.source == e) continue;
            if (n.source != entt::null && reg.valid(n.source) && friendly(e, n.source)) continue;
            const float d = glm::length(n.position - pos);
            if (d > n.radius * p.hearing) continue;
            if (!p.heard || d < nearest) {
                p.heard = true;
                p.noise = n.position;
                p.noiseSource = n.source;
                nearest = d;
            }
        }
    }

    // Alert sharing.
    for (const auto& [from, target] : spotted) {
        const auto& src = reg.get<Perception>(from);
        if (!src.shareAlerts) continue;
        const glm::vec3 at = positionOf(reg, from);
        for (const auto [e, p, t] : reg.view<Perception, scene::Transform>().each()) {
            if (e == from || p.target != entt::null || reg.all_of<Dead>(e)) continue;
            // An actor-specific dispute cannot enlist neutral bystanders.
            if (!friendly(e, from) || !hostile(e, target)) continue;
            if (glm::length(glm::vec3{t.x, t.y, t.z} - at) > src.alertRadius) continue;
            p.target = target;
            p.sees = false;
            p.alerted = true;
            p.hasLastKnown = true;
            p.lastKnown = positionOf(reg, target);
            p.sinceSeen = 0.0f;
            ctx.events.enqueue(Alerted{e, target, from});
        }
    }
}

} // namespace obskur::rpg
