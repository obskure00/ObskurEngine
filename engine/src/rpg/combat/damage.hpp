#pragma once

// The damage pipeline and combat feel (ARCHITECTURE.md §15.6, roadmap M12.7).
//
// Damage comes from data: a DamageRulesDef record (folder `combat/`, the record "rules"; the
// defaults below without one) gives the formula and the stats it reads:
//
//     damage = formula(attack, defence, power, resist, level, targetLevel)
//     default: max(1, attack * power / 100 * (1 - resist) - defence)
//
// `attack` and `defence` are the attacker's and target's stats named by the rules, `power` and
// the element come from the attacker's swing (Attacker::power, ::element), `resist` is the
// target's stat `<resistPrefix><element>` (0 when it has none). A critical hit, with the
// attacker's crit stat as its chance (rolled on the scene's seeded generator), multiplies the
// result by critMultiplier. The result is rounded half up to a whole number of at least 0.
//
// The CombatSystem turns every Hit into that damage on the target's health stat and the feel:
//
//   - knockback: the target is pushed away from the attacker at `knockback` units/s, fading over
//     knockbackTime, with a small hop (knockbackHop) when it is on the ground;
//   - poise: a Poise component loses poiseDamage per hit; at zero the target staggers for its
//     staggerTime (no control) and its poise refills;
//   - invulnerability: a Hurtbox with iframes is disabled for that long after a hit;
//   - hitstop: attacker and target freeze (TimeScale 0, velocity held) for `hitstop` seconds;
//   - screen shake when the target is the camera's focus or the hit is critical;
//   - hit flash: the target's sprite flashes white for flashTime;
//   - damage numbers: a DamageNumber entity rises from the hit and fades;
//   - death: a Died from the stats system marks the entity Dead, disables its hurtbox and
//     swing, stops its body and plays its "death" clip when its sheet has one.
//
// It sends Damaged for each hit that dealt damage.

#include "core/rng.hpp"
#include "rpg/combat/hitboxes.hpp"
#include "rpg/stats/formula.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/data/records.hpp"
#include "sim/scene/reflect.hpp"

#include <entt/entity/entity.hpp>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace obskur::scene {
class Scene;
}

namespace obskur::rpg {

struct DamageRulesDef {
    std::string id;
    std::string formula = "max(1, attack * power / 100 * (1 - resist) - defence)";
    std::string attackStat = "attack";
    std::string defenceStat = "defence";
    std::string resistPrefix = "resist_";
    std::string critStat = "crit"; // a chance 0–1
    double critMultiplier = 1.5;
    std::string healthStat = "hp";
    double knockback = 90.0; // units/s
    double knockbackTime = 0.15;
    double knockbackHop = 40.0; // vz
    double poiseDamage = 10.0;
    double hitstop = 0.05;
    double shake = 2.0; // pixels
    double flashTime = 0.1;
};
OBSKUR_RECORD(DamageRulesDef, id, formula, attackStat, defenceStat, resistPrefix, critStat,
              critMultiplier, healthStat, knockback, knockbackTime, knockbackHop, poiseDamage,
              hitstop, shake, flashTime)

void registerDamageRecords(data::Records& records); // folder "combat"

struct DamageResult {
    int amount = 0;
    bool critical = false;
    double attack = 0, defence = 0, power = 0, resist = 0;
    double raw = 0.0; // before the crit and rounding
};

struct DamageForecast {
    DamageResult normal;
    int criticalAmount = 0;
    double criticalChance = 0.0;
    double mean() const {
        return normal.amount + (criticalAmount - normal.amount) * criticalChance;
    }
};

class DamageRules {
public:
    // The formula may read attack, defence, power, resist, level and targetLevel.
    static std::optional<DamageRules> make(DamageRulesDef def, std::string* error = nullptr);
    // The "rules" record of `combat/`, or the defaults.
    static std::optional<DamageRules> fromRecords(const data::Records& records,
                                                  std::string* error = nullptr);

    const DamageRulesDef& def() const { return def_; }

    // Either stat block may be null (its stats read 0, its level 1).
    DamageForecast forecast(const StatBlock* attacker, const StatBlock* target, double power,
                            std::string_view element) const;
    DamageResult compute(const StatBlock* attacker, const StatBlock* target, double power,
                         std::string_view element, Rng& rng) const;

private:
    DamageRulesDef def_;
    Formula formula_ = Formula::constant(0.0);
};

// Component: poise against staggering.
struct Poise {
    float max = 30.0f;
    float regen = 15.0f; // per second
    float staggerTime = 0.4f;
    float current = 30.0f; // runtime
};
OBSKUR_COMPONENT(Poise, max, regen, staggerTime)

// Runtime components of the feel.
// Owned by the active phase of a defensive action. Independent of damage i-frames.
struct DefenseWindow {
    bool parry = false;
    float stagger = 0.0f;
    std::uint64_t opened = 0; // simulation tick of entry
};
struct Parried {
    entt::entity defender = entt::null;
    entt::entity attacker = entt::null;
};

struct Stagger {
    float time = 0.0f; // no control while above 0
};
struct Knockback {
    glm::vec2 velocity{0.0f};
    float time = 0.0f;
    float total = 0.0f;
    bool constant = false; // a dash keeps its speed; a knockback fades out
};
struct Invulnerable {
    float time = 0.0f;
};
struct Hitstop {
    float time = 0.0f;
    float previousScale = -1.0f; // the entity's own TimeScale, restored after; negative: none
};
struct Flash {
    float time = 0.0f;
};
struct Dead {};

// A floating damage number: drawn by the engine at its Transform, rising and fading.
struct DamageNumber {
    std::string text;
    glm::u8vec4 colour{255, 255, 255, 255};
    float age = 0.0f;
    float life = 0.8f;
    entt::entity attacker = entt::null;
    entt::entity target = entt::null;
};

// Event: a hit dealt damage.
struct Damaged {
    entt::entity attacker = entt::null;
    entt::entity target = entt::null;
    int amount = 0;
    bool critical = false;
    std::string element;
    DamageResult breakdown{};
};

void registerDamageTypes(); // Poise

class CombatSystem {
public:
    CombatSystem(scene::Scene& scene, DamageRules rules);
    ~CombatSystem();
    CombatSystem(const CombatSystem&) = delete;
    CombatSystem& operator=(const CombatSystem&) = delete;

    const DamageRules& rules() const { return rules_; }

private:
    void onHit(const Hit& hit);
    void onDied(const Died& died);
    void update(scene::SystemContext& ctx);

    friend struct ProjectCombat; // atomically replace validated project definitions
    scene::Scene* scene_;
    DamageRules rules_;
    std::vector<Hit> hits_;
    std::vector<entt::entity> deaths_;
};

} // namespace obskur::rpg
