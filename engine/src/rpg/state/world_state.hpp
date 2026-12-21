#pragma once

// The world state (ARCHITECTURE.md §15.1, roadmap M11.3): the single store of story progress.
//   - Typed values under dotted keys: flags (bool), integers, numbers and text, and counters
//     (integers changed by add). Every change calls the listeners with the old and new value.
//   - Per-map deltas keyed by persistent ids (§7.5): map objects removed for good, component
//     fields changed, and prefabs spawned to stay. Loading a map applies its deltas after the
//     map's own entities are spawned.
//   - The world clock: play time in seconds, advanced by fixed steps while the world runs, and
//     the time of day.
// Everything round-trips through JSON (the save games of M14 build on it).

#include "sim/scene/components.hpp"
#include "sim/scene/prefab.hpp"

#include <entt/entity/registry.hpp>

#include <glm/vec3.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace obskur::rpg {

using StateValue = std::variant<bool, std::int64_t, double, std::string>;

struct WorldStateChanged {
    std::string key;
    std::optional<StateValue> before; // nullopt: the key was not set
    StateValue after;
};

// What happened to one map's objects.
struct MapDelta {
    std::set<std::uint32_t> removed; // Tiled object ids
    struct FieldChange {
        std::string component;
        std::string field;
        scene::FieldValue value;
    };
    std::map<std::uint32_t, std::vector<FieldChange>> changed; // by object id, in write order
    struct Spawned {
        std::string prefab; // a virtual path
        glm::vec3 pos{0.0f};
    };
    std::vector<Spawned> spawned;
    bool empty() const { return removed.empty() && changed.empty() && spawned.empty(); }
};

class WorldState {
public:
    // Values.
    std::optional<StateValue> get(std::string_view key) const;
    void set(std::string_view key, StateValue value);
    bool flag(std::string_view key) const;       // false when unset or not a flag
    void setFlag(std::string_view key, bool on) { set(key, on); }
    std::int64_t integer(std::string_view key) const; // 0 when unset; numbers are truncated
    double number(std::string_view key) const;        // 0 when unset; integers widen
    std::string text(std::string_view key) const;     // empty when unset or not text
    // Adds to an integer counter (from 0) and returns the new count.
    std::int64_t add(std::string_view key, std::int64_t by = 1);
    void erase(std::string_view key);
    const std::map<std::string, StateValue, std::less<>>& values() const { return values_; }

    // Change listeners; the id removes one again.
    using Listener = std::function<void(const WorldStateChanged&)>;
    std::uint64_t listen(Listener listener);
    void unlisten(std::uint64_t id);
    std::size_t listenerCount() const { return listeners_.size(); }

    // Per-map deltas, by PersistentId::map.
    // Removes e for good when it came from a map (it has a PersistentId), recording the removal;
    // destroys it at the end of the phase either way. False when it had no persistent id.
    bool removeForGood(scene::Scene& scene, entt::entity e);
    // Takes a map object off its map for good without destroying it (a companion who joins the
    // party): the removal is recorded and e loses its PersistentId. False when it had none.
    bool takeFromMap(entt::registry& registry, entt::entity e);
    // Sets a component field on e (scene::setField) and, for a map object, records it.
    bool setPersistentField(entt::registry& registry, entt::entity e, std::string_view component,
                            std::string_view field, const scene::FieldValue& value,
                            const scene::PrefabContext& ctx = {});
    // Records a prefab spawned on a map that stays there (the caller spawns it now).
    void recordSpawn(std::uint32_t map, std::string prefab, glm::vec3 pos);
    const MapDelta* delta(std::uint32_t map) const;
    // Applies a map's removals and field changes to the entities just spawned from it (spawns
    // are the caller's, through spawned()). Returns the number of entities changed or removed.
    std::size_t applyDelta(scene::Scene& scene, std::uint32_t map,
                           const scene::PrefabContext& ctx = {}) const;

    // The world clock.
    double playSeconds() const { return playSeconds_; }
    void advance(double seconds) { playSeconds_ += seconds; }
    // The time of day, 0–24 hours (M13.5): the engine keeps it from the scene's day cycle each
    // step and gives it to every map it loads, so the clock runs on across maps and saves.
    // nullopt until the world has run (a new game keeps its environment's hour).
    std::optional<double> hour() const { return hour_; }
    void setHour(double hours) { hour_ = hours; }

    std::string toJson() const;
    // Replaces everything with a toJson() document; false (nothing changed) when malformed.
    bool fromJson(std::string_view json, std::string* error = nullptr);

private:
    void changed(std::string_view key, std::optional<StateValue> before, const StateValue& after);

    std::map<std::string, StateValue, std::less<>> values_;
    std::map<std::uint32_t, MapDelta> deltas_;
    std::map<std::uint64_t, Listener> listeners_;
    std::uint64_t nextListener_ = 1;
    double playSeconds_ = 0.0;
    std::optional<double> hour_;
};

} // namespace obskur::rpg
