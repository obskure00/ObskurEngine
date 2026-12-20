#include "rpg/ai/brain.hpp"

#include "rpg/abilities/abilities.hpp"
#include "rpg/ai/perception.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/combat/attack_intent.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/stats/stats.hpp"
#include "rpg/stats/status.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <numbers>

namespace obskur::rpg {

namespace {

constexpr float kHomeRadius = 8.0f;
constexpr float kStrafeStep = 16.0f;
constexpr float kFleeStep = 48.0f;

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

std::vector<std::string_view> split(std::string_view s, char sep) {
    std::vector<std::string_view> out;
    while (!s.empty()) {
        const auto at = s.find(sep);
        const std::string_view part = trim(s.substr(0, at));
        if (!part.empty()) out.push_back(part);
        if (at == std::string_view::npos) break;
        s.remove_prefix(at + 1);
    }
    return out;
}

bool number(std::string_view s, double& out) {
    // strtod: Apple's libc++ has no floating-point from_chars.
    const std::string text(trim(s));
    char* end = nullptr;
    out = std::strtod(text.c_str(), &end);
    return !text.empty() && end == text.c_str() + text.size();
}

// "x y z; x y z" (z optional).
std::vector<glm::vec3> parsePoints(std::string_view text) {
    std::vector<glm::vec3> out;
    for (const std::string_view p : split(text, ';')) {
        const auto parts = split(p, ' ');
        double v[3] = {0.0, 0.0, 0.0};
        if (parts.size() < 2 || parts.size() > 3) continue;
        bool ok = true;
        for (std::size_t i = 0; i < parts.size(); ++i) ok = ok && number(parts[i], v[i]);
        if (ok) {
            out.push_back(
                {static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2])});
        }
    }
    return out;
}

glm::vec3 positionOf(const entt::registry& reg, entt::entity e) {
    const auto& t = reg.get<scene::Transform>(e);
    return {t.x, t.y, t.z};
}

float xyDistance(glm::vec3 a, glm::vec3 b) {
    return glm::length(glm::vec2(a) - glm::vec2(b));
}

} // namespace

void checkAttacks(entt::registry& reg, AbilitySystem& abilities) {
    for (const auto [e, intent] : reg.view<AttackIntent>().each()) {
        const auto* action = reg.try_get<Abilities>(e);
        if (!action || action->phase == AbilityPhase::Idle) {
            reg.remove<AttackIntent>(e);
            continue;
        }
        const auto* brain = reg.try_get<Brain>(e);
        const auto* senses = reg.try_get<Perception>(e);
        const auto* status = reg.try_get<Statuses>(e);
        const bool lost = !senses || !senses->sees || senses->target != intent.target ||
                          !reg.valid(intent.target) || reg.all_of<Dead>(intent.target);
        if (!brain || brain->def != intent.brain || brain->state != "attack" ||
            reg.any_of<Dead, Stagger>(e) || (status && status->effects.hasFlag("stunned")) ||
            (action->phase == AbilityPhase::Startup && lost))
            abilities.cancel(e);
    }
}

// --- records --------------------------------------------------------------------------------

void registerBrainRecords(data::Records& records) {
    records.registerType<BrainDef>("brains");
}

std::optional<BrainLibrary> BrainLibrary::build(std::span<const BrainDef> defs,
                                                std::vector<std::string>* errors) {
    BrainLibrary lib;
    bool ok = true;
    const auto fail = [&](const std::string& id, const std::string& why) {
        ok = false;
        if (errors) errors->push_back(std::format("{}: {}", id, why));
    };
    for (const BrainDef& def : defs) {
        Brain b;
        b.def = def;
        // "slash 3, bolt 1"
        for (const std::string_view entry : split(def.abilities, ',')) {
            const auto parts = split(entry, ' ');
            Attack a;
            a.ability = std::string(parts[0]);
            if (parts.size() > 2 || (parts.size() == 2 && !number(parts[1], a.weight)) ||
                a.weight <= 0.0) {
                fail(def.id, std::format("bad ability entry '{}'", entry));
                continue;
            }
            a.maxRange = def.attackRange;
            b.attacks.push_back(std::move(a));
        }
        // "slash 0-20, bolt 40-120"
        for (const std::string_view entry : split(def.ranges, ',')) {
            const auto parts = split(entry, ' ');
            const auto it = std::find_if(b.attacks.begin(), b.attacks.end(),
                                         [&](const Attack& a) { return a.ability == parts[0]; });
            if (it == b.attacks.end()) {
                fail(def.id, std::format("range for '{}', which is not in abilities", parts[0]));
                continue;
            }
            const auto dash = parts.size() == 2 ? parts[1].find('-') : std::string_view::npos;
            double lo = 0.0;
            double hi = 0.0;
            if (dash == std::string_view::npos || !number(parts[1].substr(0, dash), lo) ||
                !number(parts[1].substr(dash + 1), hi) || lo < 0.0 || hi < lo) {
                fail(def.id, std::format("bad range entry '{}'", entry));
                continue;
            }
            it->minRange = lo;
            it->maxRange = hi;
        }
        if (def.combat != "none" && stockGroup(def.combat) == BrainGroup::Calm) {
            fail(def.id, std::format("combat state '{}' is a calm state", def.combat));
        }
        lib.brains_[def.id] = std::move(b);
    }
    if (!ok) return std::nullopt;
    return lib;
}

std::optional<BrainLibrary> BrainLibrary::fromRecords(const data::Records& records,
                                                      std::vector<std::string>* errors) {
    std::vector<BrainDef> defs;
    for (const std::string& id : records.ids<BrainDef>())
        defs.push_back(*records.find<BrainDef>(id));
    return build(defs, errors);
}

const BrainLibrary::Brain* BrainLibrary::find(std::string_view id) const {
    const auto it = brains_.find(id);
    return it == brains_.end() ? nullptr : &it->second;
}

BrainGroup stockGroup(std::string_view s) {
    if (s == "idle" || s == "wander" || s == "patrol" || s == "guard" || s == "follow") {
        return BrainGroup::Calm;
    }
    if (s == "chase" || s == "attack" || s == "strafe" || s == "investigate") {
        return BrainGroup::Alert;
    }
    if (s == "return") return BrainGroup::Return;
    if (s == "flee") return BrainGroup::Flee;
    if (s == "dead") return BrainGroup::Dead;
    return BrainGroup::None;
}

void registerBrainTypes() {
    scene::registerComponent<Brain>();
}

// --- BrainSystem ----------------------------------------------------------------------------

BrainSystem::BrainSystem(scene::Scene& scene, std::shared_ptr<const BrainLibrary> library,
                         std::shared_ptr<const NavGrid> grid, AbilitySystem* abilities)
    : scene_(&scene), library_(std::move(library)), abilities_(abilities) {
    registerBrainTypes();
    setGrid(std::move(grid));
    scene.systems().add(scene::Phase::Ai, "brains",
                        [this](scene::SystemContext& ctx) { update(ctx); });
}

BrainSystem::~BrainSystem() {
    scene_->systems().remove("brains");
}

void BrainSystem::setGrid(std::shared_ptr<const NavGrid> grid) {
    grid_ = std::move(grid);
    paths_ = grid_ ? std::make_unique<PathService>(*grid_) : nullptr;
    // Walks in progress are asked again on the new grid.
    for (const auto [e, brain] : scene_->registry().view<Brain>().each()) {
        brain.request = 0;
        if (brain.moving) {
            brain.moving = false;
            const glm::vec3 goal = brain.goal;
            moveTo(e, brain, goal);
        }
    }
}

void BrainSystem::addState(std::string name, CustomState state) {
    custom_[std::move(name)] = std::move(state);
}

void BrainSystem::removeState(std::string_view name) {
    if (const auto it = custom_.find(name); it != custom_.end()) custom_.erase(it);
}

bool BrainSystem::hasState(std::string_view name) const {
    return stockGroup(name) != BrainGroup::None || custom_.contains(name);
}

BrainGroup BrainSystem::groupOf(std::string_view state) const {
    const BrainGroup g = stockGroup(state);
    if (g != BrainGroup::None) return g;
    const auto it = custom_.find(state);
    return it == custom_.end() ? BrainGroup::None : it->second.group;
}

void BrainSystem::stop(entt::entity e, Brain& brain) {
    if (brain.request != 0 && paths_) paths_->release(brain.request);
    brain.request = 0;
    brain.moving = false;
    if (auto* m = scene_->registry().try_get<NavMover>(e)) clearPath(*m);
}

void BrainSystem::moveTo(entt::entity e, Brain& brain, glm::vec3 goal) {
    if (!paths_) return;
    if (brain.moving && glm::length(goal - brain.goal) < 1.0f) return;
    if (brain.request != 0) paths_->release(brain.request);
    brain.goal = goal;
    brain.moving = true;
    brain.request = paths_->request(positionOf(scene_->registry(), e), goal);
}

bool BrainSystem::arrived(entt::entity e, const Brain& brain) const {
    if (brain.request != 0) return false;
    const auto* m = scene_->registry().try_get<NavMover>(e);
    return m == nullptr || m->arrived;
}

void BrainSystem::change(scene::SystemContext& ctx, entt::entity e, Brain& brain,
                         std::string_view to) {
    const auto* def = library_ ? library_->find(brain.def) : nullptr;
    if (def != nullptr) {
        if (const auto it = custom_.find(brain.state); it != custom_.end() && it->second.exit) {
            BrainContext bc{*this, ctx, e, brain, *def};
            it->second.exit(bc);
        }
    }
    const std::string from = brain.state;
    brain.state = std::string(to);
    brain.stateTime = 0.0f;
    brain.timer = 0.0f;
    if (to == "idle" || to == "attack" || to == "dead" || to == "patrol" || to == "return" ||
        to == "investigate" || to == "flee" || to == "strafe") {
        stop(e, brain);
    }
    if (to == "investigate" && def != nullptr)
        brain.timer = static_cast<float>(def->def.searchTime);
    if (to == "strafe") brain.strafeSide = -brain.strafeSide;
    if (def != nullptr) {
        if (const auto it = custom_.find(to); it != custom_.end() && it->second.enter) {
            BrainContext bc{*this, ctx, e, brain, *def};
            it->second.enter(bc);
        }
    }
    ctx.events.enqueue(BrainChanged{e, from, brain.state});
}

bool BrainSystem::startAttack(scene::SystemContext& ctx, entt::entity e, Brain& brain,
                              const BrainLibrary::Brain& def, float distance) {
    auto& reg = ctx.registry;
    const auto* p = reg.try_get<Perception>(e);
    if (p == nullptr || p->target == entt::null) return false;
    // The abilities that fit the distance, picked by weight.
    std::vector<const BrainLibrary::Attack*> fit;
    double total = 0.0;
    for (const auto& a : def.attacks) {
        if (distance < a.minRange || distance > a.maxRange) continue;
        if (abilities_ != nullptr) {
            const auto* ab = reg.try_get<Abilities>(e);
            if (ab == nullptr) continue;
            if (const auto cd = ab->cooldowns.find(a.ability);
                cd != ab->cooldowns.end() && cd->second > 0.0f) {
                continue;
            }
        }
        fit.push_back(&a);
        total += a.weight;
    }
    std::string chosen;
    if (def.attacks.empty()) {
        if (distance > def.def.attackRange) return false;
    } else {
        if (fit.empty()) return false;
        double r = ctx.rng.nextDouble() * total;
        const BrainLibrary::Attack* pick = fit.back();
        for (const auto* a : fit) {
            if (r < a->weight) {
                pick = a;
                break;
            }
            r -= a->weight;
        }
        chosen = pick->ability;
    }
    const glm::vec3 at = positionOf(reg, p->target);
    if (abilities_ != nullptr && !chosen.empty()) {
        if (abilities_->use(e, chosen, at) != UseResult::Used) return false;
        const auto& library = abilities_->library();
        const auto& action = *library.find(chosen);
        if (action.area || action.hitbox || action.projectile) {
            const auto origin = positionOf(reg, e);
            const auto delta = glm::vec2(at - origin);
            const auto forward =
                glm::length(delta) > 1e-4f ? glm::normalize(delta) : glm::vec2{1, 0};
            AttackIntent intent;
            intent.target = p->target;
            intent.brain = brain.def;
            intent.origin = origin;
            intent.aim = at;
            intent.center = origin + glm::vec3(forward * float(action.def.areaOffset), 0);
            intent.radius = float(action.def.areaRadius);
            intent.area = action.area;
            intent.melee = action.hitbox;
            intent.projectile = action.projectile;
            if (action.projectile)
                intent.projectileRadius = float(library.projectile(action.def.projectile)->radius);
            reg.emplace_or_replace<AttackIntent>(e, std::move(intent));
        }
    } else {
        ctx.events.enqueue(BrainAttack{e, p->target, chosen});
    }
    brain.ability = chosen;
    change(ctx, e, brain, "attack");
    return true;
}

void BrainSystem::update(scene::SystemContext& ctx) {
    auto& reg = ctx.registry;
    if (!library_) return;
    std::vector<entt::entity> actors;
    for (const auto [e, brain, t] : reg.view<Brain, scene::Transform>().each()) actors.push_back(e);
    for (const entt::entity e : actors) {
        if (!reg.valid(e)) continue;
        if (!reg.all_of<NavMover>(e)) reg.emplace<NavMover>(e);
        Brain& brain = reg.get<Brain>(e);
        const auto* def = library_->find(brain.def);
        if (def == nullptr) continue;
        think(ctx, e, brain, *def);
    }
    deliverPaths();
}

void BrainSystem::deliverPaths() {
    if (!paths_) return;
    paths_->step();
    auto& reg = scene_->registry();
    for (const auto [e, brain] : reg.view<Brain>().each()) {
        if (brain.request == 0) continue;
        const PathStatus s = paths_->status(brain.request);
        if (s == PathStatus::Pending) continue;
        if (s == PathStatus::Found) {
            if (auto* m = reg.try_get<NavMover>(e))
                setPath(*m, paths_->path(brain.request)->points);
        } else if (auto* m = reg.try_get<NavMover>(e)) {
            clearPath(*m);
        }
        paths_->release(brain.request);
        brain.request = 0;
    }
}

void BrainSystem::think(scene::SystemContext& ctx, entt::entity e, Brain& brain,
                        const BrainLibrary::Brain& def) {
    auto& reg = ctx.registry;
    const glm::vec3 pos = positionOf(reg, e);
    if (!brain.hasHome) {
        brain.home = pos;
        brain.hasHome = true;
    }
    // A follower's home is its leader (M13.6): it leashes to the leader and returns to it.
    auto* follower = reg.try_get<Follower>(e);
    const bool following = follower != nullptr && follower->leader != entt::null &&
                           reg.valid(follower->leader) &&
                           reg.all_of<scene::Transform>(follower->leader);
    if (following) brain.home = positionOf(reg, follower->leader);
    if (brain.state.empty()) change(ctx, e, brain, def.def.calm);
    brain.stateTime += ctx.dt;
    // Back near the leader is home enough.
    if (following && brain.state == "return" &&
        xyDistance(pos, brain.home) <= follower->spacing + kHomeRadius) {
        change(ctx, e, brain, def.def.calm);
    }

    if (reg.all_of<Dead>(e)) {
        if (brain.state != "dead") change(ctx, e, brain, "dead");
        return;
    }
    const auto* p = reg.try_get<Perception>(e);
    const bool hasTarget = p != nullptr && p->target != entt::null && reg.valid(p->target);

    // Fleeing, from any state.
    BrainGroup g = groupOf(brain.state);
    if (def.def.fleeBelow > 0.0 && hasTarget && g != BrainGroup::Flee) {
        if (const auto* s = reg.try_get<Stats>(e);
            s != nullptr && s->block.has(def.def.healthStat)) {
            const double max = s->block.get(def.def.healthStat);
            if (max > 0.0 && s->block.current(def.def.healthStat) / max < def.def.fleeBelow) {
                change(ctx, e, brain, "flee");
            }
        }
    }

    // The group's transitions.
    g = groupOf(brain.state);
    const bool fights = def.def.combat != "none";
    if (g == BrainGroup::Calm) {
        if (hasTarget && fights) {
            change(ctx, e, brain, def.def.combat);
        } else if (p != nullptr && p->heard && fights) {
            brain.search = p->noise;
            change(ctx, e, brain, "investigate");
        }
    } else if (g == BrainGroup::Alert) {
        const double leash = brain.leash > 0.0f ? brain.leash : def.def.leash;
        if (xyDistance(pos, brain.home) > leash) {
            change(ctx, e, brain, "return");
        } else if ((brain.state == "chase" || brain.state == "strafe" || brain.state == "attack") &&
                   !hasTarget) {
            brain.search = p != nullptr && p->hasLastKnown ? p->lastKnown : pos;
            change(ctx, e, brain, "investigate");
        } else if (brain.state == "investigate" && hasTarget && fights &&
                   def.def.combat != "investigate") {
            change(ctx, e, brain, def.def.combat);
        } else if (brain.state == "investigate" && p != nullptr && p->heard) {
            brain.search = p->noise;
            brain.timer = static_cast<float>(def.def.searchTime);
            moveTo(e, brain, brain.search);
        }
    }
    runState(ctx, e, brain, def);
    // The follower system steers only while the brain is in its follow state.
    if (follower != nullptr) follower->paused = brain.state != "follow";
}

void BrainSystem::runState(scene::SystemContext& ctx, entt::entity e, Brain& brain,
                           const BrainLibrary::Brain& def) {
    auto& reg = ctx.registry;
    const glm::vec3 pos = positionOf(reg, e);
    const auto* p = reg.try_get<Perception>(e);
    const bool hasTarget = p != nullptr && p->target != entt::null && reg.valid(p->target) &&
                           reg.all_of<scene::Transform>(p->target);
    const glm::vec3 targetPos =
        hasTarget ? (p->sees ? positionOf(reg, p->target) : p->lastKnown) : pos;
    const std::string& s = brain.state;

    // Walks straight to a nearby point when the grid allows it.
    const auto step = [&](glm::vec3 to) {
        if (grid_ == nullptr) return false;
        const auto a = grid_->locate(pos);
        const auto b = grid_->locate(to);
        if (!a || !b || !walkableLine(*grid_, *a, *b)) return false;
        stop(e, brain);
        brain.moving = true;
        brain.goal = grid_->point(*b);
        if (auto* m = reg.try_get<NavMover>(e)) setPath(*m, {brain.goal});
        return true;
    };

    if (s == "follow") {
        // The Follower component walks it after the leader.
    } else if (s == "idle" || s == "dead") {
        if (brain.moving) stop(e, brain);
    } else if (s == "wander") {
        if (!brain.moving || arrived(e, brain)) {
            brain.moving = false;
            brain.timer -= ctx.dt;
            if (brain.timer <= 0.0f && grid_ != nullptr) {
                brain.timer = static_cast<float>(def.def.wanderPause);
                const float angle = ctx.rng.nextFloat() * 2.0f * std::numbers::pi_v<float>;
                const float r = ctx.rng.nextFloat() * static_cast<float>(def.def.wanderRadius);
                const glm::vec3 to =
                    brain.home + glm::vec3{std::cos(angle) * r, std::sin(angle) * r, 0.0f};
                if (const auto c = grid_->locate(to); c && grid_->walkable(*c)) {
                    moveTo(e, brain, grid_->point(*c));
                }
            }
        }
    } else if (s == "patrol") {
        const std::vector<glm::vec3> points = parsePoints(brain.patrol);
        if (points.empty()) return;
        if (brain.moving && arrived(e, brain)) {
            brain.patrolIndex = (brain.patrolIndex + 1) % points.size();
            brain.moving = false;
        }
        if (!brain.moving) moveTo(e, brain, points[brain.patrolIndex % points.size()]);
    } else if (s == "guard") {
        if (xyDistance(pos, brain.home) > kHomeRadius) {
            moveTo(e, brain, brain.home);
        } else if (brain.moving && arrived(e, brain)) {
            stop(e, brain);
        }
    } else if (s == "chase") {
        if (!hasTarget) return;
        const float d = xyDistance(pos, targetPos);
        if (p->sees && startAttack(ctx, e, brain, def, d)) return;
        if (!p->sees && brain.moving && arrived(e, brain)) {
            brain.search = p->lastKnown;
            change(ctx, e, brain, "investigate");
            return;
        }
        if (!brain.moving || glm::length(targetPos - brain.goal) > def.def.repath ||
            arrived(e, brain)) {
            moveTo(e, brain, targetPos);
        }
    } else if (s == "attack") {
        if (brain.moving) stop(e, brain);
        bool done = brain.stateTime >= 0.3f;
        if (abilities_ != nullptr && !brain.ability.empty()) {
            const auto* ab = reg.try_get<Abilities>(e);
            done = ab == nullptr || (ab->phase == AbilityPhase::Idle && brain.stateTime > ctx.dt);
        }
        if (done) change(ctx, e, brain, def.def.strafeTime > 0.0 ? "strafe" : def.def.combat);
    } else if (s == "strafe") {
        if (brain.stateTime >= def.def.strafeTime) {
            change(ctx, e, brain, def.def.combat);
            return;
        }
        if (!brain.moving || arrived(e, brain)) {
            const glm::vec2 away = glm::vec2(pos) - glm::vec2(targetPos);
            const float len = glm::length(away);
            const glm::vec2 dir = len > 1.0e-3f ? away / len : glm::vec2{1.0f, 0.0f};
            const glm::vec2 side = glm::vec2{-dir.y, dir.x} * brain.strafeSide;
            if (!step(pos + glm::vec3(side * kStrafeStep, 0.0f))) {
                brain.strafeSide = -brain.strafeSide;
                step(pos - glm::vec3(side * kStrafeStep, 0.0f));
            }
        }
    } else if (s == "investigate") {
        if (!brain.moving) moveTo(e, brain, brain.search);
        if (arrived(e, brain)) {
            brain.timer -= ctx.dt;
            if (brain.timer <= 0.0f) change(ctx, e, brain, "return");
        }
    } else if (s == "return") {
        if (xyDistance(pos, brain.home) <= kHomeRadius) {
            change(ctx, e, brain, def.def.calm);
            return;
        }
        if (!brain.moving) {
            moveTo(e, brain, brain.home);
        } else if (arrived(e, brain)) {
            change(ctx, e, brain, def.def.calm); // as close as it can get
        }
    } else if (s == "flee") {
        if (!hasTarget || (p != nullptr && xyDistance(pos, targetPos) > p->sightRange)) {
            change(ctx, e, brain, "return");
            return;
        }
        if (!brain.moving || arrived(e, brain)) {
            const glm::vec2 away = glm::vec2(pos) - glm::vec2(targetPos);
            const float len = glm::length(away);
            const glm::vec2 dir = len > 1.0e-3f ? away / len : glm::vec2{1.0f, 0.0f};
            // Straight away if it can, else turned aside (a wall or the map's edge behind).
            for (const float turn : {0.0f, 45.0f, -45.0f, 90.0f, -90.0f}) {
                const float r = turn * std::numbers::pi_v<float> / 180.0f;
                const glm::vec2 d{dir.x * std::cos(r) - dir.y * std::sin(r),
                                  dir.x * std::sin(r) + dir.y * std::cos(r)};
                if (step(pos + glm::vec3(d * kFleeStep, 0.0f))) break;
            }
        }
    } else if (const auto it = custom_.find(s); it != custom_.end()) {
        if (it->second.update) {
            BrainContext bc{*this, ctx, e, brain, def};
            if (auto next = it->second.update(bc); next && *next != brain.state) {
                change(ctx, e, brain, *next);
            }
        }
    }
}

} // namespace obskur::rpg
