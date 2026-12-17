#pragma once

// Stats, modifiers, resources and levels (ARCHITECTURE.md §15.3, roadmap M12.1).
//
// Stats are records, not code. A StatDef has a base value or a formula over other stats and
// `level` ("maxHp": "20 + 5 * vit + 2 * level"); a StatSheet compiles every StatDef once, checks
// the names and orders the stats so each comes after the ones it reads (a loop is an error).
//
// A StatBlock is one actor's stats over a shared sheet. Each stat's value is
//
//   clamp((base or formula + Σ flat) × (1 + Σ add%) × Π mul, min, max)
//
// with modifiers that name their source (an item, a status, an ability) and may expire after a
// duration in seconds. Values are cached: a change to a base, the level or a modifier marks the
// stat and the stats that read it, and only those are computed again on the next read.
//
// Resource stats (health, mana, stamina) also have a current value, kept within [0, value];
// when the max changes the current value is clamped, not scaled. A resource whose def says
// `deathAtZero` reports reaching zero once (onDepleted), which the Stats component turns into
// a Died event.
//
// Levels: a LevelCurve gives the experience needed to reach each level ("100 * level ^ 1.5",
// evaluated with level = the level being reached); an ActorClass names its curve and the
// attribute growth per level ("vit 2, str 1.5"). addExperience levels up as often as the
// experience allows, up to the curve's max level.

#include "rpg/stats/formula.hpp"
#include "sim/data/records.hpp"

#include <entt/entity/fwd.hpp>

#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::rpg {

struct StatDef {
    std::string id;
    std::string name;    // a string-table key for menus
    double value = 0.0;  // the base value when there is no formula ("base" names a parent record)
    std::string formula; // over other stats and `level`; empty: the base
    double min = 0.0;
    double max = 1.0e9;
    bool resource = false;    // has a current value (health, mana)
    bool deathAtZero = false; // a resource whose reaching zero is death
};

struct LevelCurve {
    std::string id;
    std::string xp = "100 * level"; // experience to reach `level` from the one below
    int maxLevel = 99;
};

struct ActorClass {
    std::string id;
    std::string name;
    data::Ref<LevelCurve> curve;
    std::string growth; // per level: "vit 2, str 1.5" (commas or spaces; '=' or ':' allowed)
};

OBSKUR_RECORD(StatDef, id, name, value, formula, min, max, resource, deathAtZero)
OBSKUR_RECORD(LevelCurve, id, xp, maxLevel)
OBSKUR_RECORD(ActorClass, id, name, curve, growth)

// Registers StatDef ("stats"), LevelCurve ("levels") and ActorClass ("classes").
void registerStatRecords(data::Records& records);

class StatSheet {
public:
    // Compiles the defs; nullopt with every problem in *errors ("maxHp: ...").
    static std::optional<StatSheet> build(std::span<const StatDef> defs,
                                          std::vector<std::string>* errors = nullptr);
    // Every StatDef record.
    static std::optional<StatSheet> fromRecords(const data::Records& records,
                                                std::vector<std::string>* errors = nullptr);

    static constexpr std::size_t kNone = std::numeric_limits<std::size_t>::max();
    std::size_t index(std::string_view id) const;
    std::size_t size() const { return stats_.size(); }
    const StatDef& def(std::size_t i) const { return stats_[i].def; }

private:
    friend class StatBlock;
    struct Entry {
        StatDef def;
        std::optional<Formula> formula;
        std::vector<std::size_t> reads;   // formula name → stat index (kLevel for `level`)
        std::vector<std::size_t> readers; // stats whose formulas read this one
    };
    static constexpr std::size_t kLevel = kNone - 1;
    std::vector<Entry> stats_;
    std::vector<std::size_t> order_; // dependencies first
    std::vector<std::size_t> levelReaders_;
};

enum class ModifierKind : std::uint8_t { Flat, AddPercent, Multiply };

struct Modifier {
    std::string stat;
    ModifierKind kind = ModifierKind::Flat;
    double value = 0.0; // Flat: added; AddPercent: 0.1 is +10 %; Multiply: a factor
    std::string source; // "item:iron_sword", "status:poison"
    double duration = -1.0; // seconds; negative: until removed
};

// A compiled LevelCurve with an ActorClass's growth.
struct Progression {
    Formula xp = Formula::constant(100.0);
    int maxLevel = 99;
    std::vector<std::pair<std::string, double>> growth; // attribute, per level

    static std::optional<Progression> make(const LevelCurve& curve, std::string_view growth = {},
                                           std::string* error = nullptr);
    static std::optional<Progression>
    fromClass(const data::Records& records, std::string_view classId, std::string* error = nullptr);
    // Experience needed to reach `level` from the level below.
    std::int64_t toReach(int level) const;
};

class StatBlock {
public:
    StatBlock() = default;
    explicit StatBlock(std::shared_ptr<const StatSheet> sheet);

    const StatSheet* sheet() const { return sheet_.get(); }
    bool has(std::string_view stat) const;

    // The stat's value (0 for an unknown stat).
    double get(std::string_view stat) const;
    double get(std::size_t stat) const;
    double base(std::string_view stat) const;
    void setBase(std::string_view stat, double value);

    void restoreExperience(std::int64_t xp) { xp_ = xp; }
    std::vector<Modifier> modifiers() const {
        std::vector<Modifier> out;
        for (const auto& mod : mods_) out.push_back(mod.m);
        return out;
    }
    int level() const { return level_; }
    void setLevel(int level);

    // Returns the modifier's id (0 for an unknown stat).
    std::uint32_t addModifier(Modifier m);
    bool removeModifier(std::uint32_t id);
    // Removes every modifier from source; returns how many.
    std::size_t removeSource(std::string_view source);
    std::size_t modifierCount() const { return mods_.size(); }
    // Advances durations by dt seconds; expired modifiers go.
    void tick(double dt);

    // Resources.
    double current(std::string_view stat) const;
    void setCurrent(std::string_view stat, double value);
    // Lowers the current value (not below 0); returns what was taken.
    double damage(std::string_view stat, double amount);
    // Raises it (not above the stat's value); returns what was given.
    double heal(std::string_view stat, double amount);
    // Called once when a deathAtZero resource reaches 0 (again only after it rose above 0).
    std::function<void(std::string_view stat)> onDepleted;
    // The deathAtZero resources that reached 0 since the last call (the Stats system's queue).
    std::vector<std::string> takeDepleted();

    // Levels.
    std::int64_t experience() const { return xp_; } // into the current level
    // Adds experience; levels up (raising grown attributes) while it suffices; returns the
    // levels gained.
    int addExperience(std::int64_t amount, const Progression& progression);

    // Computations since construction (to show the cache works).
    std::uint64_t computations() const { return computations_; }

private:
    struct Mod {
        std::uint32_t id = 0;
        std::size_t stat = 0;
        Modifier m;
    };
    void markDirty(std::size_t stat);
    void compute(std::size_t stat) const;
    void clampResource(std::size_t stat);

    std::shared_ptr<const StatSheet> sheet_;
    std::vector<double> bases_;
    std::vector<double> current_;
    std::vector<bool> depleted_;
    std::vector<std::string> depletedQueue_;
    std::vector<Mod> mods_;
    std::uint32_t nextMod_ = 1;
    int level_ = 1;
    std::int64_t xp_ = 0;
    mutable std::vector<double> values_;
    mutable std::vector<bool> dirty_;
    mutable std::uint64_t computations_ = 0;
};

// The component: an entity's stat block. addStatSystems ticks modifier durations each fixed
// step and turns a deathAtZero resource reaching 0 into a Died event (§15.3).
struct Stats {
    StatBlock block;
};
struct Died {
    entt::entity entity;
    std::string stat;
};

} // namespace obskur::rpg

namespace obskur::scene {
class Scene;
}

namespace obskur::rpg {
// Adds the stat system to the scene's Gameplay phase.
void addStatSystems(scene::Scene& scene);
} // namespace obskur::rpg
