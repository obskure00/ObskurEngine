#include "app/engine_mounts.hpp"

#include "app/engine.hpp"
#include "sim/anim/saddle.hpp"
#include "sim/anim/show_frame.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/prefab.hpp"
#include "sim/scene/shadow.hpp"
#include "sim/world/terrain_walls.hpp"

#include <glm/geometric.hpp>

#include <cmath>
#include <utility>

namespace obskur {
namespace {
using anim::PersonalMount;
using scene::Transform;

constexpr float kFootHeight = 22.f;
constexpr float kReach = 20.f;

bool clearPath(scene::Scene& scene, entt::entity owner, glm::vec3 target, float height) {
    auto& reg = scene.registry();
    const auto& body = reg.get<physics::Body>(owner);
    const auto& t = reg.get<Transform>(owner);
    const glm::vec2 from{t.x, t.y}, to{target};
    if (!body.onGround || std::abs(t.z - target.z) > 0.5f || glm::distance(from, to) > kReach)
        return false;
    const auto& map = scene.map();
    // Do not whistle or climb across a hole, step, beam or other occupant.
    for (int i = 0; i <= 10; ++i) {
        const auto point = from + (to - from) * (float(i) / 10.f);
        const auto floor = world::groundZ(map, point, t.z + 0.5f);
        if (!floor || std::abs(*floor - target.z) > 0.5f) return false;
        const auto ceiling = world::ceilingZ(map, {point, *floor}, 0.f);
        if (ceiling && *ceiling < *floor + height) return false;
    }
    auto& physics = scene.physics();
    const auto ignore = entt::to_integral(owner);
    return !physics.blockedCircle(to, body.radius, target.z, target.z + height, ignore) &&
           !physics.castCircle(from, to, body.radius, t.z, t.z + height, ignore);
}

void release(scene::Scene& level, entt::entity e, PersonalMount& m, const anim::Saddle& saddle,
             const std::string& map) {
    auto& reg = level.registry();
    auto& a = reg.get<anim::Animator>(e);
    auto& body = reg.get<physics::Body>(e);
    auto& control = reg.get<scene::PlayerControl>(e);
    const auto& t = reg.get<Transform>(e);
    m.parkedMap = map;
    m.x = t.x;
    m.y = t.y;
    m.z = t.z;
    m.facing = a.direction;
    m.horse = a.sheet;
    m.rideSpeed = control.speed;
    m.rideHeight = body.height;
    control.speed *= 0.65f;
    body.height = kFootHeight;
    if (auto* layers = reg.try_get<scene::SpriteLayers>(e)) layers->remove("saddle");
    a = {.sheet = m.foot, .clip = control.strideClip, .direction = m.facing};
    anim::showPose(reg.get<scene::Sprite>(e), a, level.assets()->get<anim::SpriteSheet>(a.sheet));
    level.teleport(e, saddle.release);
}

bool summon(scene::Scene& level, entt::entity e, PersonalMount& m, const std::string& map) {
    const auto& t = level.registry().get<Transform>(e);
    for (auto offset :
         {glm::vec2{10, -10}, glm::vec2{-10, 10}, glm::vec2{10, 10}, glm::vec2{-10, -10}}) {
        const glm::vec3 at{t.x + offset.x, t.y + offset.y, t.z};
        if (!clearPath(level, e, at, m.rideHeight)) continue;
        m.x = at.x;
        m.y = at.y;
        m.z = at.z;
        m.parkedMap = map;
        return true;
    }
    return false;
}
} // namespace

std::string checkMount(Engine& engine, const scene::Prefab& actor, const world::TiledMap& map,
                       std::set<std::string>& ids) {
    const auto field = [&](std::string_view part, std::string_view name) -> std::string {
        for (const auto& component : actor.components)
            if (component.type == part)
                for (const auto& f : component.fields)
                    if (f.name == name) return f.value.text;
        return {};
    };
    if (auto why = anim::mountProblem(actor); !why.empty()) return why;
    const auto id = field("PersonalMount", "id");
    if (id.empty()) return {};
    if (!ids.insert(id).second) return "Duplicate personal mount " + id;
    const auto parked = field("PersonalMount", "parkedMap");
    if (parked.empty() && !ridingAllowed(map)) return "Mounted in a no-riding area";
    auto& assets = engine.assets();
    if (!parked.empty() && !assets.vfs().exists(parked)) return "Missing parking map " + parked;
    const auto mare = assets.loadNow<anim::SpriteSheet>(
        parked.empty() ? field("Animator", "sheet") : field("PersonalMount", "horse"));
    const auto rider = assets.loadNow<anim::SpriteSheet>(field("Saddle", "rider"));
    const auto foot = assets.loadNow<anim::SpriteSheet>(field("PersonalMount", "foot"));
    if (!mare.ready() || !rider.ready() || !foot.ready())
        return "Missing personal mount sheet for " + id;
    const auto stride = field("PlayerControl", "strideClip");
    for (int i = 0; i < 8; ++i) {
        const auto facing = static_cast<anim::Direction>(i);
        if (!anim::validSaddle(*mare, *rider, facing) || foot->findClip(stride, facing).clip < 0)
            return "Incomplete personal mount animations for " + id;
    }
    return {};
}

bool ridingAllowed(const world::TiledMap& map) {
    return !world::propertyFlag(map.properties, "indoor") &&
           !world::propertyFlag(map.properties, "noRiding");
}

bool mountsCanTravel(const entt::registry& reg, const world::TiledMap& to) {
    for (auto [e, m, s] : reg.view<PersonalMount, anim::Saddle>().each())
        if (s.transitioning || (!m.parked() && !ridingAllowed(to))) return false;
    return true;
}

void syncMounts(Engine& engine) {
    auto& level = engine.scene();
    auto& reg = level.registry();
    for (auto [e, v] : reg.view<HorseVisual>().each()) {
        if (!reg.valid(v.owner) || !reg.all_of<PersonalMount>(v.owner)) reg.destroy(e);
    }
    const auto* map = engine.tiledMap();
    for (auto [owner, m] : reg.view<PersonalMount>().each()) {
        entt::entity horse = entt::null;
        for (auto [e, v] : reg.view<HorseVisual>().each())
            if (v.owner == owner) horse = e;
        // Keep the same component pools across a transition for editor rewind.
        if (horse == entt::null) {
            horse = reg.create();
            reg.emplace<HorseVisual>(horse, owner);
            reg.emplace<scene::Sprite>(horse);
            reg.emplace<scene::BlobShadow>(horse, 11.f, 0.72f);
            reg.emplace<anim::Animator>(horse);
            level.teleport(horse, {m.x, m.y, m.z});
        }
        const bool here = map && m.parked() && m.parkedMap == map->path;
        reg.get<scene::Sprite>(horse).visible = here;
        reg.get<scene::BlobShadow>(horse).enabled = here;
        if (!here) {
            reg.get<anim::Animator>(horse).sheet = assets::kNoAsset;
            continue;
        }
        const auto& t = reg.get<Transform>(horse);
        if (t.x != m.x || t.y != m.y || t.z != m.z) level.teleport(horse, {m.x, m.y, m.z});
        auto& a = reg.get<anim::Animator>(horse);
        if (a.sheet != m.horse || a.direction != m.facing) {
            a = {.sheet = m.horse, .clip = "beside", .direction = m.facing, .playing = false};
            if (engine.assets().state(a.sheet) == assets::AssetState::Ready)
                anim::showPose(reg.get<scene::Sprite>(horse), a,
                               engine.assets().get<anim::SpriteSheet>(a.sheet));
        }
    }
}

void stepMounts(Engine& engine) {
    auto& level = engine.scene();
    auto& reg = level.registry();
    const auto* map = engine.tiledMap();
    if (!map) return;
    for (auto [e, m, s, control, body, a] :
         reg.view<PersonalMount, anim::Saddle, scene::PlayerControl, physics::Body,
                  anim::Animator>()
             .each()) {
        if (s.transitioning || s.mounted || !reg.all_of<scene::Sprite, Transform>(e)) continue;
        if (!m.parked()) {
            release(level, e, m, s, map->path);
            continue;
        }
        const bool call = level.input().pressed(m.summon);
        const bool toggle = std::exchange(s.toggle, false);
        if (!call && !toggle && !level.input().pressed(s.action)) continue;
        s.blocked = true;
        if (!ridingAllowed(*map) || control.moving || !body.onGround ||
            engine.assets().state(m.horse) != assets::AssetState::Ready ||
            engine.assets().state(s.rider) != assets::AssetState::Ready)
            continue;
        if (call) {
            s.blocked = !summon(level, e, m, map->path);
            continue;
        }
        const glm::vec3 at{m.x, m.y, m.z};
        if (m.parkedMap != map->path || !clearPath(level, e, at, m.rideHeight) ||
            !anim::validSaddle(engine.assets().get<anim::SpriteSheet>(m.horse),
                               engine.assets().get<anim::SpriteSheet>(s.rider), m.facing))
            continue;
        level.teleport(e, at);
        body.height = m.rideHeight;
        control.speed = m.rideSpeed;
        a = {.sheet = m.horse, .clip = "mount", .direction = m.facing};
        anim::showPose(reg.get<scene::Sprite>(e), a,
                       engine.assets().get<anim::SpriteSheet>(a.sheet));
        reg.get_or_emplace<scene::SpriteLayers>(e).set(
            {.name = "saddle", .path = {}, .image = s.rider});
        m.parkedMap.clear();
        s.transitioning = true;
        s.blocked = false;
    }
    syncMounts(engine);
}
} // namespace obskur
