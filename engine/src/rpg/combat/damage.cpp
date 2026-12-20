#include "rpg/combat/damage.hpp"

#include "core/log.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/stats/status.hpp"
#include "sim/anim/animator.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace obskur::rpg {

namespace {

constexpr float kNumberRise = 24.0f; // units per second
constexpr float kShakeSeconds = 0.2f;

double statOf(const StatBlock* block, std::string_view stat) {
    return block != nullptr && block->has(stat) ? block->get(stat) : 0.0;
}

} // namespace

void registerDamageRecords(data::Records& records) {
    records.registerType<DamageRulesDef>("combat");
}

void registerDamageTypes() {
    scene::registerComponent<Poise>();
}

// --- rules -------------------------------------------------------------------------------------

std::optional<DamageRules> DamageRules::make(DamageRulesDef def, std::string* error) {
    std::string why;
    auto f = Formula::compile(def.formula, &why);
    if (!f) {
        if (error != nullptr) *error = "formula " + why;
        return std::nullopt;
    }
    for (const std::string& n : f->names()) {
        if (n != "attack" && n != "defence" && n != "power" && n != "resist" && n != "level" &&
            n != "targetLevel") {
            if (error != nullptr) {
                *error = "formula reads " + n +
                         "; it can read attack, defence, power, resist, level and targetLevel";
            }
            return std::nullopt;
        }
    }
    DamageRules r;
    r.def_ = std::move(def);
    r.formula_ = std::move(*f);
    return r;
}

std::optional<DamageRules> DamageRules::fromRecords(const data::Records& records,
                                                    std::string* error) {
    if (const DamageRulesDef* d = records.find<DamageRulesDef>("rules")) return make(*d, error);
    return make(DamageRulesDef{}, error);
}

DamageForecast DamageRules::forecast(const StatBlock* attacker, const StatBlock* target,
                                     double power, std::string_view element) const {
    const double values[] = {
        statOf(attacker, def_.attackStat),
        statOf(target, def_.defenceStat),
        power,
        statOf(target, def_.resistPrefix + std::string(element)),
        attacker != nullptr ? static_cast<double>(attacker->level()) : 1.0,
        target != nullptr ? static_cast<double>(target->level()) : 1.0,
    };
    const auto index = [](std::string_view n) -> std::size_t {
        if (n == "attack") return 0;
        if (n == "defence") return 1;
        if (n == "power") return 2;
        if (n == "resist") return 3;
        if (n == "level") return 4;
        return 5;
    };
    DamageResult r;
    r.attack = values[0];
    r.defence = values[1];
    r.power = values[2];
    r.resist = values[3];
    r.raw = formula_.evaluate([&](std::size_t i) { return values[index(formula_.names()[i])]; });
    const auto rounded = [](double value) {
        if (!(value > 0.0)) return 0;
        if (value >= std::numeric_limits<int>::max()) return std::numeric_limits<int>::max();
        return static_cast<int>(std::floor(value + 0.5));
    };
    r.amount = rounded(r.raw);
    return {r, rounded(r.raw * def_.critMultiplier),
            std::clamp(statOf(attacker, def_.critStat), 0.0, 1.0)};
}

DamageResult DamageRules::compute(const StatBlock* attacker, const StatBlock* target, double power,
                                  std::string_view element, Rng& rng) const {
    const auto prediction = forecast(attacker, target, power, element);
    auto r = prediction.normal;
    // Keep the gameplay random stream unchanged for attackers without crit.
    if (prediction.criticalChance > 0.0 && rng.nextDouble() < prediction.criticalChance) {
        r.critical = true;
        r.amount = prediction.criticalAmount;
    }
    return r;
}

// --- the system --------------------------------------------------------------------------------

CombatSystem::CombatSystem(scene::Scene& scene, DamageRules rules)
    : scene_(&scene), rules_(std::move(rules)) {
    registerDamageTypes();
    // onHit queues responses during dispatch. Allocate the pool before iteration.
    (void)scene.events().sink<Parried>();
    scene.events().sink<Hit>().connect<&CombatSystem::onHit>(*this);
    scene.events().sink<Died>().connect<&CombatSystem::onDied>(*this);
    scene.systems().add(scene::Phase::Gameplay, "combat",
                        [this](scene::SystemContext& ctx) { update(ctx); });
}

CombatSystem::~CombatSystem() {
    scene_->events().sink<Hit>().disconnect<&CombatSystem::onHit>(*this);
    scene_->events().sink<Died>().disconnect<&CombatSystem::onDied>(*this);
    scene_->systems().remove("combat");
}

void CombatSystem::onHit(const Hit& hit) {
    // Sample at contact. The damage queue drains next step, when the window
    // might already have closed or a new one might have opened.
    auto& reg = scene_->registry();
    if (!reg.valid(hit.target)) return;
    if (const auto* window = reg.try_get<DefenseWindow>(hit.target);
        window && !reg.any_of<Dead, Stagger>(hit.target)) {
        if (reg.all_of<Invulnerable>(hit.target)) return;
        if (window->parry) {
            if (window->stagger > 0 && reg.valid(hit.attacker) && hit.attacker != hit.target &&
                !reg.all_of<Dead>(hit.attacker)) {
                auto& stagger = reg.get_or_emplace<Stagger>(hit.attacker);
                stagger.time = std::max(stagger.time, window->stagger);
            }
            scene_->events().enqueue(Parried{hit.target, hit.attacker});
        }
        return;
    }
    hits_.push_back(hit);
}

void CombatSystem::onDied(const Died& died) {
    deaths_.push_back(died.entity);
}

void CombatSystem::update(scene::SystemContext& ctx) {
    auto& reg = ctx.registry;
    const DamageRulesDef& d = rules_.def();

    // Hits of the previous step, in the order they were sent.
    std::vector<Hit> hits;
    hits.swap(hits_);
    for (const Hit& hit : hits) {
        const entt::entity t = hit.target;
        // The dead take no more hits, nor do the invulnerable: a hit sent in the same step as an
        // earlier one's i-frames (or a dodge roll's) is dropped.
        if (!reg.valid(t) || reg.any_of<Dead, Invulnerable>(t)) continue;
        const auto* attacker =
            reg.valid(hit.attacker) ? reg.try_get<Attacker>(hit.attacker) : nullptr;
        const auto* aStats = reg.valid(hit.attacker) ? reg.try_get<Stats>(hit.attacker) : nullptr;
        auto* tStats = reg.try_get<Stats>(t);
        const std::string element = !hit.element.empty()  ? hit.element
                                    : attacker != nullptr ? attacker->element
                                                          : "physical";
        const double power = hit.power >= 0.0f     ? double(hit.power)
                             : attacker != nullptr ? double(attacker->power)
                                                   : 100.0;
        const DamageResult r =
            rules_.compute(aStats != nullptr ? &aStats->block : nullptr,
                           tStats != nullptr ? &tStats->block : nullptr, power, element, ctx.rng);
        if (!hit.status.empty() && tStats != nullptr) {
            if (auto* st = reg.try_get<Statuses>(t)) st->effects.apply(tStats->block, hit.status);
        }
        if (tStats != nullptr && r.amount > 0) tStats->block.damage(d.healthStat, r.amount);
        ctx.events.enqueue(Damaged{.attacker = hit.attacker,
                                   .target = t,
                                   .amount = r.amount,
                                   .critical = r.critical,
                                   .element = element,
                                   .breakdown = r});

        const auto& tt = reg.get<scene::Transform>(t);
        auto* body = reg.try_get<physics::Body>(t);
        // The number rises from above the target's head.
        const float top = body != nullptr ? body->height : 16.0f;
        const entt::entity number = ctx.scene.spawn({tt.x, tt.y, tt.z + top});
        reg.emplace<DamageNumber>(
            number, DamageNumber{.text = std::to_string(r.amount) + (r.critical ? "!" : ""),
                                 .colour = r.critical ? glm::u8vec4{255, 220, 64, 255}
                                                      : glm::u8vec4{255, 255, 255, 255},
                                 .age = 0.0f,
                                 .life = 0.8f,
                                 .attacker = hit.attacker,
                                 .target = t});

        // Knockback away from the attacker, with a hop from the ground.
        if (body != nullptr && reg.valid(hit.attacker)) {
            const auto& at = reg.get<scene::Transform>(hit.attacker);
            glm::vec2 dir{tt.x - at.x, tt.y - at.y};
            const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
            dir = len > 1e-4f ? dir / len : glm::vec2{0.70710678f, 0.70710678f};
            const auto kb = static_cast<float>(d.knockback);
            const auto kbTime = static_cast<float>(d.knockbackTime);
            // Zero push must not erase a dash accepted since this contact was queued.
            if (kb != 0.f && kbTime > 0.f)
                reg.emplace_or_replace<Knockback>(t, Knockback{dir * kb, kbTime, kbTime, false});
            if (body->onGround && d.knockbackHop > 0.0)
                body->vz = static_cast<float>(d.knockbackHop);
        }
        // Poise and stagger.
        if (auto* p = reg.try_get<Poise>(t)) {
            p->current -= static_cast<float>(d.poiseDamage);
            if (p->current <= 0.0f) {
                reg.emplace_or_replace<Stagger>(t, Stagger{p->staggerTime});
                p->current = p->max;
            }
        }
        // Invulnerability frames.
        if (auto* hb = reg.try_get<Hurtbox>(t); hb != nullptr && hb->iframes > 0.0f) {
            reg.emplace_or_replace<Invulnerable>(t, Invulnerable{hb->iframes});
            hb->enabled = false;
        }
        // Hitstop on both.
        for (const entt::entity e : {t, hit.attacker}) {
            if (!reg.valid(e) || d.hitstop <= 0.0) continue;
            float previous = -1.0f;
            if (const auto* h = reg.try_get<Hitstop>(e)) {
                previous = h->previousScale; // already frozen: keep what it had before
            } else if (const auto* ts = reg.try_get<scene::TimeScale>(e)) {
                previous = ts->scale;
            }
            reg.emplace_or_replace<Hitstop>(e, Hitstop{static_cast<float>(d.hitstop), previous});
            reg.emplace_or_replace<scene::TimeScale>(e, scene::TimeScale{0.0f});
        }
        // Shake when the camera's focus is hit, or on a critical hit.
        const auto focus = ctx.scene.camera().target();
        if ((focus && *focus == t) || r.critical) {
            ctx.scene.camera().shake(static_cast<float>(d.shake), kShakeSeconds);
        }
        // Flash.
        if (auto* sprite = reg.try_get<scene::Sprite>(t); sprite != nullptr && d.flashTime > 0.0) {
            reg.emplace_or_replace<Flash>(t, Flash{static_cast<float>(d.flashTime)});
            sprite->flash = true;
        }
    }

    // Deaths.
    std::vector<entt::entity> deaths;
    deaths.swap(deaths_);
    for (const entt::entity e : deaths) {
        if (!reg.valid(e) || reg.all_of<Dead>(e)) continue;
        reg.emplace<Dead>(e);
        if (auto* hb = reg.try_get<Hurtbox>(e)) hb->enabled = false;
        reg.remove<Invulnerable>(e);
        if (auto* a = reg.try_get<Attacker>(e)) endSwing(*a);
        if (auto* b = reg.try_get<physics::Body>(e)) b->velocity = {0.0f, 0.0f};
        if (auto* anim = reg.try_get<anim::Animator>(e); anim != nullptr && ctx.scene.assets()) {
            const assets::AssetManager& assets = *ctx.scene.assets();
            if (assets.state(anim->sheet) == assets::AssetState::Ready &&
                assets.get<anim::SpriteSheet>(anim->sheet)
                        .findClip("death", anim->direction)
                        .clip >= 0) {
                anim->play("death");
            }
        }
    }

    // The feel, step by step.
    const float dt = ctx.dt;
    for (const auto [e, h] : reg.view<Hitstop>().each()) {
        h.time -= dt;
        if (auto* b = reg.try_get<physics::Body>(e)) b->velocity = {0.0f, 0.0f};
    }
    std::vector<entt::entity> done;
    for (const auto [e, h] : reg.view<Hitstop>().each()) {
        if (h.time <= 0.0f) done.push_back(e);
    }
    for (const entt::entity e : done) {
        const float previous = reg.get<Hitstop>(e).previousScale;
        reg.remove<Hitstop>(e);
        if (previous >= 0.0f) {
            reg.get<scene::TimeScale>(e).scale = previous;
        } else {
            reg.remove<scene::TimeScale>(e);
        }
    }
    done.clear();
    for (const auto [e, k] : reg.view<Knockback>().each()) {
        if (reg.all_of<Hitstop>(e)) continue; // frozen first, pushed after
        auto* b = reg.try_get<physics::Body>(e);
        if (k.constant) {
            // Physics still needs this tick's velocity, even for a sub-tick dash.
            // Consume only the remaining fraction, then stop on the following tick.
            if (!b || reg.all_of<Dead>(e) || k.time <= 0.f) {
                done.push_back(e);
            } else if (dt > 0.f) {
                b->velocity = k.velocity * std::min(k.time / dt, 1.f);
                k.time -= dt;
                if (k.time < 1e-6f) k.time = 0.f;
            }
            continue;
        }
        if (b && !reg.all_of<Dead>(e))
            b->velocity = k.velocity * (k.total > 0.0f ? k.time / k.total : 0.0f);
        k.time -= dt;
        if (k.time <= 0.0f) done.push_back(e);
    }
    for (const entt::entity e : done) {
        if (auto* b = reg.try_get<physics::Body>(e)) b->velocity = {0.0f, 0.0f};
        reg.remove<Knockback>(e);
    }
    done.clear();
    for (const auto [e, s] : reg.view<Stagger>().each()) {
        s.time -= dt;
        if (s.time <= 0.0f) done.push_back(e);
    }
    for (const entt::entity e : done) reg.remove<Stagger>(e);
    done.clear();
    for (const auto [e, inv] : reg.view<Invulnerable>().each()) {
        inv.time -= dt;
        if (inv.time <= 0.0f) done.push_back(e);
    }
    for (const entt::entity e : done) {
        reg.remove<Invulnerable>(e);
        if (auto* hb = reg.try_get<Hurtbox>(e); hb != nullptr && !reg.all_of<Dead>(e)) {
            hb->enabled = true;
        }
    }
    done.clear();
    for (const auto [e, f] : reg.view<Flash>().each()) {
        f.time -= dt;
        if (f.time <= 0.0f) done.push_back(e);
    }
    for (const entt::entity e : done) {
        if (auto* sprite = reg.try_get<scene::Sprite>(e)) {
            sprite->flash = false;
        }
        reg.remove<Flash>(e);
    }
    for (const auto [e, p] : reg.view<Poise>().each()) {
        if (!reg.all_of<Stagger>(e)) p.current = std::min(p.max, p.current + p.regen * dt);
    }
    for (const auto [e, n, t] : reg.view<DamageNumber, scene::Transform>().each()) {
        n.age += dt;
        t.z += kNumberRise * dt;
        if (n.age >= n.life) ctx.scene.destroyLater(e);
    }
}

} // namespace obskur::rpg
