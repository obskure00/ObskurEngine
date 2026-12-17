#pragma once

// Status effects (ARCHITECTURE.md §15.3, roadmap M12.2).
//
// A StatusEffectDef is a record (folder `statuses/`):
//
//     "poison": { "name": "status.poison", "duration": 6, "tickInterval": 1,
//                 "tickStat": "hp", "tickAmount": -2, "stacking": "stack", "maxStacks": 3,
//                 "tags": "poison", "tint": "#80ff80", "emitter": "fx/poison_bubbles",
//                 "icon": "ui/status/poison" }
//     "haste":  { "duration": 10, "modifiers": "speed *1.5, attack +10%" }
//     "stun":   { "duration": 1.5, "flags": "stunned" }
//     "warded": { "duration": 20, "immunities": "poison, stun" }
//
// - `duration` in seconds; zero or less: until removed.
// - `modifiers`, per stack: "stat +N" (flat), "stat -N", "stat +N%" (add-percent),
//   "stat *N" (multiply); commas or spaces between them.
// - `tickStat` / `tickAmount`: every `tickInterval` seconds, the amount per stack is healed
//   (positive) or dealt as damage (negative) to that resource stat.
// - `stacking`: refresh (a repeat restarts the duration), stack (adds a stack up to
//   `maxStacks` and restarts the duration) or ignore (a repeat does nothing).
// - `flags`: states other systems test (stunned, silenced, rooted).
// - `tags`: what immunities match, besides the effect's id.
// - `immunities`: tags or ids the holder is immune to while the effect lasts; applying it also
//   removes the active effects it matches.
// - visual hooks: `tint` (multiplied over all active effects), `palette`, `emitter`, `icon`.
//   The status system only reports them (StatusEffects::visuals); the presentation applies them.
//
// A StatusLibrary compiles every def once against a StatSheet. The StatusEffects component
// holds an actor's active effects and permanent immunities; its modifiers go to the actor's
// StatBlock under the source "status:<id>".

#include "rpg/stats/stats.hpp"
#include "sim/data/records.hpp"

#include <glm/vec4.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::rpg {

enum class Stacking : std::uint8_t { Refresh, Stack, Ignore };

struct StatusEffectDef {
    std::string id;
    std::string name; // a string-table key
    double duration = 5.0;
    double tickInterval = 1.0;
    std::string tickStat;
    double tickAmount = 0.0;
    Stacking stacking = Stacking::Refresh;
    int maxStacks = 1;
    std::string modifiers;
    std::string flags;
    std::string tags;
    std::string immunities;
    glm::u8vec4 tint{255, 255, 255, 255};
    std::string palette;
    std::string emitter;
    std::string icon;
};

OBSKUR_RECORD(StatusEffectDef, id, name, duration, tickInterval, tickStat, tickAmount, stacking,
              maxStacks, modifiers, flags, tags, immunities, tint, palette, emitter, icon)

// Registers the Stacking enum and the "statuses" folder.
void registerStatusRecords(data::Records& records);

// Splits "a, b c" into {"a", "b", "c"}.
std::vector<std::string> splitList(std::string_view text);

class StatusLibrary {
public:
    struct Effect {
        StatusEffectDef def;
        std::vector<Modifier> modifiers; // per stack, source "status:<id>"
        std::vector<std::string> flags;
        std::vector<std::string> tags; // includes the id
        std::vector<std::string> immunities;
    };

    // Checks every def against the sheet (modifier and tick stats exist, the tick stat is a
    // resource, intervals are positive). Errors are "id: why".
    static std::optional<StatusLibrary> build(std::span<const StatusEffectDef> defs,
                                              const StatSheet& sheet,
                                              std::vector<std::string>* errors = nullptr);
    static std::optional<StatusLibrary> fromRecords(const data::Records& records,
                                                    const StatSheet& sheet,
                                                    std::vector<std::string>* errors = nullptr);

    const Effect* find(std::string_view id) const;
    std::size_t size() const { return effects_.size(); }

private:
    std::map<std::string, Effect, std::less<>> effects_;
};

enum class ApplyResult : std::uint8_t {
    Applied,   // was not active
    Refreshed, // active; its duration restarted
    Stacked,   // active; one more stack (duration restarted)
    Ignored,   // active and its rule (or max stacks with ignore) keeps it as it is
    Immune,    // the holder is immune to it
    Unknown,   // no such effect
};

struct StatusVisuals {
    glm::u8vec4 tint{255, 255, 255, 255}; // all active tints multiplied
    std::string palette;                  // the most recently applied effect's that has one
    std::vector<std::string> emitters;    // in application order, without repeats
    std::vector<std::string> icons;
};

class StatusEffects {
public:
    struct Active {
        const StatusLibrary::Effect* effect = nullptr;
        int stacks = 1;
        double remaining = 0.0; // seconds; negative: until removed
        double tickTimer = 0.0; // seconds since the last tick
        std::uint64_t order = 0;
    };

    StatusEffects() = default;
    explicit StatusEffects(std::shared_ptr<const StatusLibrary> library)
        : library_(std::move(library)) {}

    const StatusLibrary* library() const { return library_.get(); }

    ApplyResult apply(StatBlock& stats, std::string_view id);
    bool remove(StatBlock& stats, std::string_view id);
    // Removes every effect with this tag (or id); returns how many.
    std::size_t removeTagged(StatBlock& stats, std::string_view tag);
    void clear(StatBlock& stats);

    // Advances durations and ticks; expired effects are removed and listed in takeEnded().
    void tick(StatBlock& stats, double dt);
    std::vector<std::string> takeEnded();

    bool has(std::string_view id) const { return find(id) != nullptr; }
    int stacks(std::string_view id) const;
    double remaining(std::string_view id) const;
    bool hasFlag(std::string_view flag) const;
    void restoreActive(std::string_view id, int stacks, double remaining, double timer,
                       std::uint64_t order) {
        if (auto* effect = library_ ? library_->find(id) : nullptr) {
            active_.push_back({effect, stacks, remaining, timer, order});
            if (nextOrder_ <= order) nextOrder_ = order + 1;
        }
    }
    const std::vector<Active>& active() const { return active_; }

    // Permanent immunities (a race, an item), by tag or id.
    void addImmunity(std::string tag);
    bool removeImmunity(std::string_view tag);
    bool isImmune(std::string_view id) const;

    StatusVisuals visuals() const;

private:
    const Active* find(std::string_view id) const;
    bool immuneTo(const StatusLibrary::Effect& e) const;
    void addModifiers(StatBlock& stats, const StatusLibrary::Effect& e);
    void removeAt(StatBlock& stats, std::size_t i);

    std::shared_ptr<const StatusLibrary> library_;
    std::vector<Active> active_;
    std::vector<std::string> immunities_;
    std::vector<std::string> ended_;
    std::uint64_t nextOrder_ = 0;
};

// Component: an actor's status effects. Needs a Stats component on the same entity.
struct Statuses {
    StatusEffects effects;
};

// Event: an effect ran out (not when removed by hand).
struct StatusEnded {
    entt::entity entity;
    std::string effect;
};

// The "status" system (Gameplay phase): ticks every Statuses over its Stats and sends
// StatusEnded. Add it before addStatSystems so a deadly tick sends Died in the same step.
void addStatusSystems(scene::Scene& scene);

} // namespace obskur::rpg
