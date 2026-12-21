#include "rpg/abilities/abilities.hpp"

#include "core/log.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/combat/attack_intent.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/combat/hostility.hpp"
#include "rpg/stats/stats.hpp"
#include "rpg/stats/status.hpp"
#include "sim/anim/animator.hpp"
#include "sim/anim/graph.hpp"
#include "sim/anim/pose_direction.hpp"
#include "sim/anim/sprite_sheet.hpp"
#include "sim/assets/asset_manager.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/shadow.hpp"
#include "sim/world/terrain_geometry.hpp"
#include "sim/world/tile_map.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <limits>
#include <set>

namespace obskur::rpg {

namespace {

// Whether a sphere of radius r at p touches body b (at t): its footprint grown by r in xy, and
// its height span [z, z + height] grown by r.
bool touches(const physics::Body& b, const scene::Transform& t, glm::vec3 p, float r) {
    if (p.z + r < t.z || p.z - r > t.z + b.height) return false;
    const float dx = p.x - t.x;
    const float dy = p.y - t.y;
    if (b.shape == physics::FootprintShape::Box) {
        const float ox = std::max(std::abs(dx) - b.halfExtents.x, 0.0f);
        const float oy = std::max(std::abs(dy) - b.halfExtents.y, 0.0f);
        return ox * ox + oy * oy <= r * r;
    }
    const float reach = b.radius + r;
    return dx * dx + dy * dy <= reach * reach;
}

// The velocity after bouncing off body b (at t), coming from `from`.
glm::vec3 bounceOff(const physics::Body& b, const scene::Transform& t, glm::vec3 from, glm::vec3 v,
                    float r) {
    if (b.shape == physics::FootprintShape::Box) {
        // Flip the axes on which it was outside the grown box before this step.
        if (std::abs(from.x - t.x) >= b.halfExtents.x + r) v.x = -v.x;
        if (std::abs(from.y - t.y) >= b.halfExtents.y + r) v.y = -v.y;
        return v;
    }
    glm::vec2 n{from.x - t.x, from.y - t.y};
    const float len = std::sqrt(n.x * n.x + n.y * n.y);
    if (len < 1e-4f) return {-v.x, -v.y, v.z};
    n /= len;
    const float along = v.x * n.x + v.y * n.y;
    if (along >= 0.0f) return v; // already moving away
    return {v.x - 2.0f * along * n.x, v.y - 2.0f * along * n.y, v.z};
}

constexpr float kNoGround = -std::numeric_limits<float>::infinity();

bool toNumber(const std::string& text, double& out) {
    // strtod: Apple's libc++ has no floating-point from_chars.
    char* end = nullptr;
    out = std::strtod(text.c_str(), &end);
    return !text.empty() && end == text.c_str() + text.size();
}

glm::vec3 positionOf(const entt::registry& reg, entt::entity e) {
    const auto& t = reg.get<scene::Transform>(e);
    return {t.x, t.y, t.z};
}

glm::vec2 normalised(glm::vec2 v, glm::vec2 fallback) {
    const float len = std::sqrt(v.x * v.x + v.y * v.y);
    return len > 1e-4f ? v / len : fallback;
}

// The direction the actor faces on the ground.
glm::vec2 facingOf(const entt::registry& reg, entt::entity e) {
    if (const auto* c = reg.try_get<PlayerController>(e)) return facingDirection(c->facing);
    if (const auto* p = reg.try_get<scene::PlayerControl>(e)) return facingDirection(p->facing);
    return facingDirection(scene::Facing::South);
}

// The ground's surface at a world point (ramps and stairs slope), or none in a hole or off the
// map.
float groundAt(const world::TileMap& map, glm::vec2 p) {
    const float size = static_cast<float>(map.tileSize());
    const glm::ivec2 cell{static_cast<int>(std::floor(p.x / size)),
                          static_cast<int>(std::floor(p.y / size))};
    if (!map.contains(cell) || map.level(cell) == world::kHole) return kNoGround;
    return world::surfaceZ(map, cell, p).value_or(kNoGround);
}

glm::ivec2 cellOf(const world::TileMap& map, glm::vec2 p) {
    const float size = static_cast<float>(map.tileSize());
    return {static_cast<int>(std::floor(p.x / size)), static_cast<int>(std::floor(p.y / size))};
}

bool unable(const entt::registry& reg, entt::entity e) {
    if (reg.any_of<Stagger, Dead>(e)) return true;
    if (const auto* st = reg.try_get<Statuses>(e)) return st->effects.hasFlag("stunned");
    return false;
}

bool knows(const Abilities& a, std::string_view id) {
    for (const std::string& k : splitList(a.known)) {
        if (k == id) return true;
    }
    return false;
}

Hit makeHit(entt::entity attacker, entt::entity target, glm::vec3 point, float power,
            const std::string& element, const std::string& status, std::string hitbox) {
    Hit h;
    h.attacker = attacker;
    h.target = target;
    h.hitbox = std::move(hitbox);
    h.point = point;
    h.power = power;
    h.element = element;
    h.status = status;
    return h;
}

} // namespace

void registerAbilityRecords(data::Records& records) {
    records.registerType<AbilityDef>("abilities");
    records.registerType<ProjectileDef>("projectiles");
}

void registerAbilityTypes() {
    scene::registerComponent<Abilities>();
}

bool parseCost(std::string_view text, std::vector<std::pair<std::string, double>>& out,
               std::string* error) {
    const std::vector<std::string> parts = splitList(text);
    if (parts.size() % 2 != 0) {
        if (error != nullptr) *error = std::format("'{}' is not <stat> <amount> pairs", text);
        return false;
    }
    for (std::size_t i = 0; i < parts.size(); i += 2) {
        double amount = 0.0;
        if (!toNumber(parts[i + 1], amount) || !std::isfinite(amount) || amount < 0.0) {
            if (error != nullptr) {
                *error = std::format("'{} {}' is not <stat> <amount>", parts[i], parts[i + 1]);
            }
            return false;
        }
        out.emplace_back(parts[i], amount);
    }
    return true;
}

// --- the library -------------------------------------------------------------------------------

std::optional<AbilityLibrary> AbilityLibrary::build(std::span<const AbilityDef> abilities,
                                                    std::span<const ProjectileDef> projectiles,
                                                    std::vector<std::string>* errors,
                                                    const StatSheet* sheet) {
    AbilityLibrary lib;
    bool ok = true;
    const auto problem = [&](const std::string& id, const std::string& message) {
        ok = false;
        if (errors != nullptr) errors->push_back(id + ": " + message);
    };
    for (const ProjectileDef& p : projectiles) {
        if (p.speed <= 0.0) problem(p.id, "speed must be above 0");
        if (p.arc && p.gravity <= 0.0) problem(p.id, "an arc needs gravity");
        lib.projectiles_[p.id] = p;
    }
    for (const AbilityDef& d : abilities) {
        Ability a;
        a.def = d;
        std::string why;
        if (!parseCost(d.cost, a.cost, &why)) problem(d.id, "cost: " + why);
        std::set<std::string_view> resources;
        for (const auto& [stat, amount] : a.cost) {
            if (!resources.insert(stat).second) problem(d.id, "duplicate resource " + stat);
            if (sheet == nullptr) continue;
            const std::size_t i = sheet->index(stat);
            if (i == StatSheet::kNone) {
                problem(d.id, "cost: " + stat + " is not a stat");
            } else if (!sheet->def(i).resource) {
                problem(d.id, "cost: " + stat + " is not a resource stat");
            }
        }
        for (const std::string& effect : splitList(d.effects)) {
            if (effect == "hitbox") {
                a.hitbox = true;
            } else if (effect == "projectile") {
                a.projectile = true;
            } else if (effect == "dash") {
                a.dash = true;
            } else if (effect == "area") {
                a.area = true;
            } else if (effect == "parry") {
                a.parry = true;
            } else if (effect == "dodge") {
                a.dodge = true;
            } else if (effect == "status") {
                a.status = true;
            } else {
                problem(
                    d.id,
                    effect +
                        " is not an effect (hitbox, projectile, dash, area, status, dodge, parry)");
            }
        }
        if (a.projectile && !lib.projectiles_.contains(d.projectile)) {
            problem(d.id, "projectile " + d.projectile + " is not a projectile");
        }
        if (a.status && d.selfStatus.empty()) problem(d.id, "the status effect needs selfStatus");
        if (a.parry && a.dodge) problem(d.id, "choose either parry or dodge");
        const auto timing = [&](const char* name, double seconds) {
            if (!std::isfinite(seconds) || seconds < 0 ||
                seconds > std::numeric_limits<float>::max())
                problem(d.id, std::string(name) + " must be a finite non-negative duration");
        };
        timing("cooldown", d.cooldown);
        timing("startup", d.startup);
        timing("active", d.active);
        timing("recovery", d.recovery);
        timing("parryStagger", d.parryStagger);
        timing("iframes", d.iframes);
        timing("dashTime", d.dashTime);
        if (d.inputAim == "cursor") {
            if (!a.projectile) problem(d.id, "cursor aim requires a projectile");
        } else if (d.inputAim == "move" || d.inputAim == "evade" || d.inputAim == "pose") {
            if (!a.dash) problem(d.id, "movement aim requires a dash");
        } else if (d.inputAim != "facing") {
            problem(d.id, "inputAim must be facing, cursor, pose, move or evade");
        }
        if (a.dash && (!std::isfinite(d.dashSpeed) || d.dashSpeed <= 0 ||
                       d.dashSpeed > std::numeric_limits<float>::max() || d.dashTime <= 0))
            problem(d.id, "dash needs a positive speed and duration");
        a.branches = splitList(d.combo);
        a.replacements = splitList(d.cancelInto);
        lib.abilities_[d.id] = std::move(a);
    }
    for (const auto& [id, ability] : lib.abilities_) {
        for (const auto& replacement : ability.replacements)
            if (!lib.find(replacement)) problem(id, "unknown cancelInto ability " + replacement);
        for (const auto& branch : ability.branches)
            if (!lib.find(branch)) problem(id, "unknown combo ability " + branch);
    }
    if (!ok) return std::nullopt;
    return lib;
}

std::optional<AbilityLibrary> AbilityLibrary::fromRecords(const data::Records& records,
                                                          std::vector<std::string>* errors,
                                                          const StatSheet* sheet) {
    std::vector<AbilityDef> abilities;
    for (const std::string& id : records.ids<AbilityDef>()) {
        abilities.push_back(*records.find<AbilityDef>(id));
    }
    std::vector<ProjectileDef> projectiles;
    for (const std::string& id : records.ids<ProjectileDef>()) {
        projectiles.push_back(*records.find<ProjectileDef>(id));
    }
    return build(abilities, projectiles, errors, sheet);
}

const AbilityLibrary::Ability* AbilityLibrary::find(std::string_view id) const {
    const auto it = abilities_.find(id);
    return it == abilities_.end() ? nullptr : &it->second;
}

const ProjectileDef* AbilityLibrary::projectile(std::string_view id) const {
    const auto it = projectiles_.find(id);
    return it == projectiles_.end() ? nullptr : &it->second;
}

// --- the system --------------------------------------------------------------------------------

AbilitySystem::AbilitySystem(scene::Scene& scene, std::shared_ptr<const AbilityLibrary> library,
                             std::shared_ptr<const FactionTable> factions)
    : scene_(&scene), library_(std::move(library)), factions_(std::move(factions)) {
    registerAbilityTypes();
    scene.events().sink<anim::AnimationEvent>().connect<&AbilitySystem::onAnimationEvent>(*this);
    // A boss can switch brains after physics. ProjectCombat installs this
    // check before the hitbox pass so an interrupted swing cannot do damage.
    scene.systems().add(scene::Phase::Combat, "checkAttacks",
                        [this](scene::SystemContext& ctx) { checkAttacks(ctx.registry, *this); });
    scene.systems().add(scene::Phase::Gameplay, "abilities",
                        [this](scene::SystemContext& ctx) { update(ctx); });
}

AbilitySystem::~AbilitySystem() {
    scene_->events().sink<anim::AnimationEvent>().disconnect<&AbilitySystem::onAnimationEvent>(
        *this);
    scene_->systems().remove("abilities");
    scene_->systems().remove("checkAttacks");
}

void AbilitySystem::onAnimationEvent(const anim::AnimationEvent& event) {
    const auto& reg = scene_->registry();
    if (event.name == "ability:active" || event.name == "ability:recovery" ||
        (event.name.starts_with("cast:") && reg.valid(event.entity) &&
         reg.all_of<anim::GraphPlayer>(event.entity))) {
        events_.push_back(event);
    }
}

bool AbilitySystem::hostile(entt::entity a, entt::entity b) const {
    if (a == b) return false;
    if (!factions_) return true;
    const auto& reg = scene_->registry();
    if (temporarilyHostile(reg, a, b)) return true;
    const auto* fa = reg.valid(a) ? reg.try_get<Faction>(a) : nullptr;
    const auto* fb = reg.try_get<Faction>(b);
    return factions_->relation(fa != nullptr ? fa->id : "", fb != nullptr ? fb->id : "") ==
           Relation::Hostile;
}

UseResult AbilitySystem::use(entt::entity actor, std::string_view id,
                             std::optional<glm::vec3> aim) {
    return start(actor, id, aim, std::nullopt);
}

UseResult AbilitySystem::start(entt::entity actor, std::string_view id,
                               std::optional<glm::vec3> aim,
                               std::optional<glm::vec2> dashDirection) {
    auto& reg = scene_->registry();
    const AbilityLibrary::Ability* ability = library_->find(id);
    auto* a = reg.valid(actor) ? reg.try_get<Abilities>(actor) : nullptr;
    if (ability == nullptr || a == nullptr || !knows(*a, id)) return UseResult::Unknown;
    if (unable(reg, actor)) return UseResult::Unable;
    if (a->phase != AbilityPhase::Idle) {
        const auto* previous = library_->find(a->current);
        if (!previous) return UseResult::Busy;
        const bool combo = a->phase == AbilityPhase::Recovery &&
                           std::ranges::find(previous->branches, id) != previous->branches.end();
        if (!combo && std::ranges::find(previous->replacements, id) == previous->replacements.end())
            return UseResult::Busy;
    }
    if (const auto it = a->cooldowns.find(id); it != a->cooldowns.end() && it->second > 0.0f) {
        return UseResult::Cooldown;
    }
    auto* stats = reg.try_get<Stats>(actor);
    for (const auto& [stat, amount] : ability->cost) {
        if (stats == nullptr || stats->block.current(stat) < amount) return UseResult::Cost;
    }
    // A rejected follow-up must leave the original action, cost and cooldown intact.
    id = ability->def.id;
    if (a->phase != AbilityPhase::Idle) cancel(actor);
    for (const auto& [stat, amount] : ability->cost) stats->block.damage(stat, amount);
    if (ability->def.cooldown > 0.0) {
        a->cooldowns[std::string(id)] = static_cast<float>(ability->def.cooldown);
    }
    a->current = std::string(id);
    a->aim = aim;
    a->dashDirection = dashDirection;
    a->eventDriven = false;
    a->clipSwing = false;
    if (auto* attacker = reg.try_get<Attacker>(actor)) {
        a->basePower = attacker->power;
        a->baseElement = attacker->element;
        a->baseStatus = attacker->status;
        attacker->power = static_cast<float>(ability->def.power);
        attacker->element = ability->def.element;
        attacker->status = ability->def.onHit;
    }
    // Face the aim.
    if (aim) {
        const glm::vec3 from = positionOf(reg, actor);
        const glm::vec2 dir = normalised({aim->x - from.x, aim->y - from.y}, facingOf(reg, actor));
        if (auto* c = reg.try_get<PlayerController>(actor))
            c->facing = scene::facingFrom(scene::worldToScreenDirection(dir));
    }
    // The clip, when the sheet has it.
    if (!ability->def.clip.empty() && scene_->assets() != nullptr) {
        if (auto* anim = reg.try_get<anim::Animator>(actor)) {
            const assets::AssetManager& assets = *scene_->assets();
            if (assets.state(anim->sheet) == assets::AssetState::Ready) {
                const auto& sheet = assets.get<anim::SpriteSheet>(anim->sheet);
                auto direction = anim->direction;
                if (aim && ability->def.inputAim == "cursor") {
                    const auto delta = glm::vec2(*aim - positionOf(reg, actor));
                    if (delta != glm::vec2{})
                        direction = anim::poseDirection(scene::worldToScreenDirection(delta));
                }
                const anim::ClipRef ref = sheet.findClip(ability->def.clip, direction);
                if (ref.clip >= 0) {
                    // A second use of the same one-shot must replay its frame events.
                    a->ownedClip = ability->def.clip;
                    anim->play(ability->def.clip, direction);
                    anim->clipIndex = -1;
                    anim->playing = true;
                    bool hasActive = false;
                    for (const anim::FrameEvent& ev :
                         sheet.clips[static_cast<std::size_t>(ref.clip)].events) {
                        if (ev.name == "ability:active") hasActive = true;
                        if (ev.name == "ability:recovery" && hasActive) a->eventDriven = true;
                        if (ev.name == "hitbox:on") a->clipSwing = true;
                    }
                }
            }
        }
    }
    scene_->events().enqueue(AbilityUsed{.entity = actor, .ability = std::string(id)});
    enterPhase(actor, *a, AbilityPhase::Startup);
    if (!a->eventDriven && a->phaseLeft <= 0.0f) enterPhase(actor, *a, AbilityPhase::Active);
    return UseResult::Used;
}

bool AbilitySystem::cancel(entt::entity actor) {
    auto& reg = scene_->registry();
    auto* a = reg.valid(actor) ? reg.try_get<Abilities>(actor) : nullptr;
    if (!a || a->phase == AbilityPhase::Idle) return false;
    // A cancelled wind-up must never reach a later hitbox:on. Leave a replacement
    // animation alone. A new action can replay the same clip from its first frame.
    if (auto* animator = reg.try_get<anim::Animator>(actor);
        animator && !a->ownedClip.empty() && animator->clip == a->ownedClip)
        animator->play("");
    std::erase_if(events_, [actor](const auto& event) { return event.entity == actor; });
    enterPhase(actor, *a, AbilityPhase::Idle);
    return true;
}

void AbilitySystem::enterPhase(entt::entity e, Abilities& a, AbilityPhase phase) {
    auto& reg = scene_->registry();
    const AbilityLibrary::Ability* ability = library_->find(a.current);
    auto* attacker = reg.try_get<Attacker>(e);
    const bool ownSwing = ability != nullptr && ability->hitbox && !a.clipSwing;
    if (phase == AbilityPhase::Recovery || phase == AbilityPhase::Idle) reg.remove<AttackIntent>(e);
    if (a.phase == AbilityPhase::Active) reg.remove<DefenseWindow>(e);
    a.phase = phase;
    switch (phase) {
    case AbilityPhase::Startup:
        a.phaseLeft = ability != nullptr ? static_cast<float>(ability->def.startup) : 0.0f;
        break;
    case AbilityPhase::Active:
        a.phaseLeft = ability != nullptr ? static_cast<float>(ability->def.active) : 0.0f;
        if (ability && (ability->dodge || ability->parry))
            reg.emplace_or_replace<DefenseWindow>(
                e, DefenseWindow{ability->parry, static_cast<float>(ability->def.parryStagger),
                                 scene_->stepCount()});
        if (ownSwing && attacker != nullptr) beginSwing(*attacker);
        if (ability != nullptr) runEffects(e, *ability);
        break;
    case AbilityPhase::Recovery:
        a.phaseLeft = ability != nullptr ? static_cast<float>(ability->def.recovery) : 0.0f;
        if (attacker && attacker->swinging) endSwing(*attacker);
        break;
    case AbilityPhase::Idle:
        if (attacker != nullptr) {
            if (attacker->swinging) endSwing(*attacker);
            attacker->power = a.basePower;
            attacker->element = a.baseElement;
            attacker->status = a.baseStatus;
        }
        a.ownedClip.clear();
        a.eventDriven = false;
        a.clipSwing = false;
        a.current.clear();
        a.aim.reset();
        a.dashDirection.reset();
        a.phaseLeft = 0.0f;
        break;
    }
}

void AbilitySystem::runEffects(entt::entity e, const AbilityLibrary::Ability& ability) {
    auto& reg = scene_->registry();
    const AbilityDef& d = ability.def;
    const glm::vec3 pos = positionOf(reg, e);
    const auto* a = reg.try_get<Abilities>(e);
    const glm::vec2 facing =
        a != nullptr && a->aim
            ? normalised({a->aim->x - pos.x, a->aim->y - pos.y}, facingOf(reg, e))
            : facingOf(reg, e);
    if (ability.status) {
        if (auto* st = reg.try_get<Statuses>(e)) {
            if (auto* stats = reg.try_get<Stats>(e)) st->effects.apply(stats->block, d.selfStatus);
        }
    }
    if (ability.dash) {
        const auto speed = static_cast<float>(d.dashSpeed);
        const auto time = static_cast<float>(d.dashTime);
        const auto direction = a && a->dashDirection ? *a->dashDirection : facing;
        reg.emplace_or_replace<Knockback>(e, Knockback{direction * speed, time, time, true});
        if (d.iframes > 0.0) {
            reg.emplace_or_replace<Invulnerable>(e, Invulnerable{static_cast<float>(d.iframes)});
            if (auto* hb = reg.try_get<Hurtbox>(e)) hb->enabled = false;
        }
    }
    if (ability.area) {
        const auto* intent = reg.try_get<AttackIntent>(e);
        const auto centre = intent && intent->area
                                ? intent->center
                                : pos + glm::vec3(facing * static_cast<float>(d.areaOffset), 0.0f);
        const float radius =
            intent && intent->area ? intent->radius : static_cast<float>(d.areaRadius);
        areaHit(e, centre, radius, static_cast<float>(d.power), d.element, d.onHit);
    }
    if (ability.projectile) {
        const ProjectileDef* p = library_->projectile(d.projectile);
        const glm::vec3 from = pos + glm::vec3(0.0f, 0.0f, static_cast<float>(p->height));
        glm::vec3 to = a != nullptr && a->aim
                           ? *a->aim
                           : pos + glm::vec3(facing * static_cast<float>(d.range), 0.0f);
        if (!a || !a->aim) {
            // Thrown ahead: aim at the ground there, so an arc lands on a ledge's top.
            const float ground = groundAt(scene_->map(), {to.x, to.y});
            if (ground != kNoGround) to.z = ground;
        }
        launch(e, d.projectile, from, to);
    }
}

void AbilitySystem::areaHit(entt::entity owner, glm::vec3 centre, float radius, float power,
                            const std::string& element, const std::string& status) {
    auto& reg = scene_->registry();
    auto view = reg.view<Hurtbox, physics::Body, scene::Transform>();
    for (const auto [t, hurt, body, tr] : view.each()) {
        if (t == owner || !hurt.enabled || !hostile(owner, t)) continue;
        const float dx = tr.x - centre.x;
        const float dy = tr.y - centre.y;
        const float reach = radius + body.radius;
        if (dx * dx + dy * dy > reach * reach) continue;
        // Height: the target's [z, z + height) within half the radius of the centre.
        if (tr.z > centre.z + radius * 0.5f || tr.z + body.height < centre.z - radius * 0.5f) {
            continue;
        }
        scene_->events().enqueue(
            makeHit(owner, t, {tr.x, tr.y, tr.z}, power, element, status, "area"));
    }
}

entt::entity AbilitySystem::launch(entt::entity owner, std::string_view id, glm::vec3 from,
                                   glm::vec3 to) {
    const ProjectileDef* def = library_->projectile(id);
    if (def == nullptr) {
        log::warn("abilities: {} is not a projectile", id);
        return entt::null;
    }
    auto& reg = scene_->registry();
    const glm::vec2 delta{to.x - from.x, to.y - from.y};
    const float distance = std::sqrt(delta.x * delta.x + delta.y * delta.y);
    const glm::vec2 dir =
        normalised(delta, owner != entt::null && reg.valid(owner) ? facingOf(reg, owner)
                                                                  : glm::vec2{0.0f, 1.0f});
    const auto speed = static_cast<float>(def->speed);
    glm::vec3 velocity{dir * speed, 0.0f};
    if (def->arc) {
        // Lands on `to` after distance / speed seconds: z(T) = z0 + vz·T − g·T²/2.
        const float time = std::max(distance / speed, 0.05f);
        const auto g = static_cast<float>(def->gravity);
        velocity.z = (to.z - from.z + 0.5f * g * time * time) / time;
    }
    const entt::entity e =
        !def->prefab.empty() && spawnPrefab ? spawnPrefab(def->prefab, from) : scene_->spawn(from);
    if (e == entt::null) return e;
    reg.emplace_or_replace<Projectile>(e, Projectile{.def = std::string(id),
                                                     .owner = owner,
                                                     .velocity = velocity,
                                                     .age = 0.0f,
                                                     .pierceLeft = def->pierce,
                                                     .bounceLeft = def->bounce,
                                                     .hit = {}});
    if (def->shadow && !reg.all_of<scene::BlobShadow>(e)) {
        scene::BlobShadow blob;
        blob.radius = std::max(2.0f, static_cast<float>(def->radius) + 1.0f);
        reg.emplace<scene::BlobShadow>(e, blob);
    }
    if (owner != entt::null && reg.valid(owner)) {
        if (const auto* f = reg.try_get<Faction>(owner)) reg.emplace_or_replace<Faction>(e, *f);
    }
    return e;
}

void AbilitySystem::stepProjectiles(scene::SystemContext& ctx) {
    auto& reg = ctx.registry;
    const world::TileMap& map = ctx.scene.map();
    const float dt = ctx.dt;
    std::vector<entt::entity> done;
    const auto finish = [&](entt::entity e, const Projectile& p, const ProjectileDef& def,
                            glm::vec3 at, bool wall, entt::entity prop = entt::null) {
        if (def.areaRadius > 0.0) {
            areaHit(p.owner, at, static_cast<float>(def.areaRadius), static_cast<float>(def.power),
                    def.element, def.onHit);
        }
        ctx.events.enqueue(ProjectileLanded{
            .projectile = e, .def = p.def, .position = at, .wall = wall, .prop = prop});
        done.push_back(e);
    };
    auto view = reg.view<Projectile, scene::Transform>();
    for (const auto [e, p, t] : view.each()) {
        const ProjectileDef* def = library_->projectile(p.def);
        if (def == nullptr) {
            done.push_back(e);
            continue;
        }
        p.age += dt;
        if (p.age >= static_cast<float>(def->lifetime)) {
            done.push_back(e);
            continue;
        }
        const glm::vec3 from{t.x, t.y, t.z};
        p.velocity.z -= static_cast<float>(def->gravity) * dt;
        glm::vec3 to = from + p.velocity * dt;

        // Terrain: a face in the way, or a top to land on.
        const float ground = groundAt(map, {to.x, to.y});
        if (to.z < ground) {
            const glm::ivec2 c0 = cellOf(map, {from.x, from.y});
            const glm::ivec2 c1 = cellOf(map, {to.x, to.y});
            if (c0 != c1 && from.z < ground) {
                // A face: it was below this tile's top before it crossed into it.
                if (p.bounceLeft > 0) {
                    --p.bounceLeft;
                    if (c0.x != c1.x) p.velocity.x = -p.velocity.x;
                    if (c0.y != c1.y) p.velocity.y = -p.velocity.y;
                    continue; // stays where it was this step
                }
                finish(e, p, *def, from, true);
                continue;
            }
            t.x = to.x;
            t.y = to.y;
            t.z = ground;
            finish(e, p, *def, {to.x, to.y, ground}, false);
            continue;
        }

        // Props: bodies without a hurtbox (crates, pillars, chests) stop it like a terrain
        // face, unless it was already inside one when the step began (launched from within).
        const auto r = static_cast<float>(def->radius);
        entt::entity prop = entt::null;
        for (const auto [other, body, tr] :
             reg.view<physics::Body, scene::Transform>(entt::exclude<Hurtbox, Projectile>).each()) {
            if (other == p.owner) continue;
            if (touches(body, tr, to, r) && !touches(body, tr, from, r)) {
                prop = other;
                break;
            }
        }
        if (prop != entt::null) {
            const auto& body = reg.get<physics::Body>(prop);
            const auto& tr = reg.get<scene::Transform>(prop);
            if (p.bounceLeft > 0) {
                --p.bounceLeft;
                p.velocity = bounceOff(body, tr, from, p.velocity, r);
                continue; // stays where it was this step
            }
            finish(e, p, *def, from, true, prop);
            continue;
        }
        t.x = to.x;
        t.y = to.y;
        t.z = to.z;

        // Hurtboxes.
        bool stopped = false;
        auto targets = reg.view<Hurtbox, physics::Body, scene::Transform>();
        for (const auto [target, hurt, body, tr] : targets.each()) {
            if (target == p.owner || target == e || !hurt.enabled) continue;
            if (std::find(p.hit.begin(), p.hit.end(), target) != p.hit.end()) continue;
            if (!hostile(p.owner, target)) continue;
            const float dx = tr.x - to.x;
            const float dy = tr.y - to.y;
            const float reach = r + body.radius;
            if (dx * dx + dy * dy > reach * reach) continue;
            if (to.z + r < tr.z || to.z - r > tr.z + body.height) continue;
            p.hit.push_back(target);
            if (def->areaRadius > 0.0) {
                finish(e, p, *def, to, false);
                stopped = true;
                break;
            }
            ctx.events.enqueue(makeHit(p.owner, target, to, static_cast<float>(def->power),
                                       def->element, def->onHit, "projectile:" + p.def));
            if (p.pierceLeft-- <= 0) {
                done.push_back(e);
                stopped = true;
                break;
            }
        }
        (void)stopped;
    }
    for (const entt::entity e : done) {
        reg.remove<Projectile>(e);
        ctx.scene.destroyLater(e);
    }
}

void AbilitySystem::update(scene::SystemContext& ctx) {
    auto& reg = ctx.registry;
    checkAttacks(reg, *this);
    // Interrupt before consuming queued markers. A cast may already have an
    // active event waiting from the previous animation phase.
    for (const auto [e, a] : reg.view<Abilities>().each()) {
        if (a.phase == AbilityPhase::Idle) continue;
        const auto* animator = reg.try_get<anim::Animator>(e);
        if (unable(reg, e) || !library_->find(a.current) ||
            (!a.ownedClip.empty() && (!animator || animator->clip != a.ownedClip)))
            cancel(e);
    }
    // The player's bindings: "attack slash, dodge roll".
    for (const auto [e, a] : reg.view<Abilities>().each()) {
        if (a.bindings.empty() || !reg.all_of<PlayerController>(e)) continue;
        const std::vector<std::string> parts = splitList(a.bindings);
        for (std::size_t i = 0; i + 1 < parts.size(); i += 2) {
            if (!ctx.input.pressed(parts[i])) continue;
            const auto* ability = library_->find(parts[i + 1]);
            if (!ability) break;
            const auto& d = ability->def;
            std::optional<glm::vec3> aim;
            std::optional<glm::vec2> travel;
            if (d.inputAim == "cursor") {
                if (auto ground = ctx.input.cursorGround(parts[i])) {
                    // A straight shot passes through the cursor at launch height.
                    // An arc instead lands on the caster's floor.
                    const auto* shot = library_->projectile(d.projectile);
                    const auto from = positionOf(reg, e);
                    const float z = from.z + (shot->arc ? 0.f : float(shot->height));
                    const glm::vec2 target = *ground + z;
                    const auto delta = target - glm::vec2(from);
                    if (std::abs(delta.x) + std::abs(delta.y) > 1.f) aim = glm::vec3(target, z);
                }
            } else if (d.inputAim == "pose") {
                // Capture before cancellation releases the weapon clip. A strafing
                // actor may be looking in a different direction from its movement.
                travel = facingOf(reg, e);
                if (const auto* animator = reg.try_get<anim::Animator>(e)) {
                    const auto axis = anim::poseAxis(animator->direction);
                    if (axis != glm::vec2{}) travel = scene::screenToWorldDirection(axis);
                }
            } else if (d.inputAim == "move" || d.inputAim == "evade") {
                const auto move = ctx.input.axis("move");
                travel = move != glm::vec2{}     ? scene::screenToWorldDirection(move)
                         : d.inputAim == "evade" ? -facingOf(reg, e)
                                                 : facingOf(reg, e);
            }
            start(e, d.id, aim, travel);
            break;
        }
    }
    // The clips' phase events.
    std::vector<anim::AnimationEvent> events;
    events.swap(events_);
    for (const anim::AnimationEvent& ev : events) {
        if (!reg.valid(ev.entity)) continue;
        if (ev.name.starts_with("cast:")) {
            // The graph owns playback. A payload ability uses record timing and
            // goes through the same eligibility, cost and cooldown checks as input.
            const auto id = std::string_view(ev.name).substr(5);
            const auto* payload = library_->find(id);
            if (payload && payload->def.clip.empty()) use(ev.entity, id);
            continue;
        }
        auto* a = reg.try_get<Abilities>(ev.entity);
        if (a == nullptr || !a->eventDriven) continue;
        if (ev.name == "ability:active" && a->phase == AbilityPhase::Startup) {
            enterPhase(ev.entity, *a, AbilityPhase::Active);
        } else if (ev.name == "ability:recovery" && a->phase == AbilityPhase::Active) {
            enterPhase(ev.entity, *a, AbilityPhase::Recovery);
        }
    }
    // Cooldowns and timed phases; staggered or dead actors lose their ability.
    const float dt = ctx.dt;
    for (const auto [e, a] : reg.view<Abilities>().each()) {
        for (auto it = a.cooldowns.begin(); it != a.cooldowns.end();) {
            it->second -= dt;
            it = it->second <= 1e-4f ? a.cooldowns.erase(it) : std::next(it);
        }
        if (a.phase == AbilityPhase::Idle) continue;
        if (unable(reg, e)) {
            cancel(e);
            continue;
        }
        // An event-driven clip times startup and active; recovery always runs on its time.
        if (a.eventDriven && a.phase != AbilityPhase::Recovery) continue;
        // A zero-startup guard entered from input must still cover this tick's
        // Combat phase. Timed startup otherwise opens the window in the loop below.
        if (const auto* defense = reg.try_get<DefenseWindow>(e);
            defense && defense->opened == ctx.step && a.phaseLeft > 0.0f)
            continue;
        a.phaseLeft -= dt;
        // A small tolerance, so phases of whole steps end on their step despite rounding.
        while (a.phase != AbilityPhase::Idle && a.phaseLeft <= 1e-4f) {
            const float over = a.phaseLeft;
            const AbilityPhase next = a.phase == AbilityPhase::Startup  ? AbilityPhase::Active
                                      : a.phase == AbilityPhase::Active ? AbilityPhase::Recovery
                                                                        : AbilityPhase::Idle;
            enterPhase(e, a, next);
            if (next == AbilityPhase::Idle) break;
            a.phaseLeft += over;
            if (a.eventDriven) break;
        }
    }
    stepProjectiles(ctx);
}

} // namespace obskur::rpg
