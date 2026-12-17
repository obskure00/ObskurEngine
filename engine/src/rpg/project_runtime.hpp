#pragma once

// Immutable definitions shared by the party. Both cook and the player run the
// same checks before the scene is modified.
#include "rpg/abilities/abilities.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/stats/status.hpp"
#include "sim/data/game_manifest.hpp"

namespace obskur::rpg {
struct ProjectRuntime {
    std::shared_ptr<const StatSheet> stats;
    std::shared_ptr<const StatusLibrary> statuses;

    std::shared_ptr<const FactionTable> factions;
    std::shared_ptr<const AbilityLibrary> abilities;
    std::optional<DamageRules> damage;

    std::optional<std::string> checkBindings(std::string_view known,
                                             std::string_view bindings) const;

    static std::optional<ProjectRuntime> build(const ProjectSystems& systems,
                                               const data::Records& records, std::string& error);
};

// Registration follows declaration order. Disconnect all listeners while their scene still lives.
struct ProjectCombat {
    ProjectCombat(scene::Scene& scene, const ProjectRuntime& runtime);
    AbilitySystem abilities;
    CombatSystem damage;
    HitboxSystem hitboxes;
};
} // namespace obskur::rpg
