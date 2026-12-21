#pragma once

// Immutable definitions shared by the party. Both cook and the player run the
// same checks before the scene is modified.
#include "rpg/abilities/abilities.hpp"
#include "rpg/ai/brain.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/ai/perception.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/party/party.hpp"
#include "rpg/stats/status.hpp"
#include "sim/data/game_manifest.hpp"

namespace obskur::rpg {
class SkillTree;
class Reputation;
class Crafting;

struct ProjectRuntime {
    ProjectSystems systems;
    std::shared_ptr<const StatSheet> stats;
    std::shared_ptr<const StatusLibrary> statuses;
    std::shared_ptr<const SkillTree> skills;
    std::shared_ptr<const Reputation> reputation;
    std::shared_ptr<const Crafting> crafting;

    std::shared_ptr<const FactionTable> factions;
    std::shared_ptr<const AbilityLibrary> abilities;
    std::optional<DamageRules> damage;
    std::shared_ptr<const BrainLibrary> brains;
    std::shared_ptr<const EnemyLibrary> enemies;
    std::shared_ptr<const ItemLibrary> items;

    std::optional<std::string> checkBindings(std::string_view known,
                                             std::string_view bindings) const;

    static std::optional<ProjectRuntime> build(const ProjectSystems& systems,
                                               const data::Records& records, std::string& error);
};

// One instance per project scene. Map changes reuse listeners and replace spatial data.
struct ProjectActors {
    ProjectActors(scene::Scene& scene, const ProjectRuntime& runtime, AbilitySystem& abilities,
                  WorldState& world);
    ~ProjectActors();
    void rebuild(std::vector<world::WallSegment> walls);
    WorldState& state;
    scene::Scene& scene;
    ProjectRuntime definitions;
    PerceptionSystem perception;
    BrainSystem brains;
    EnemySystem enemies;
    Party party;
};

// Registration follows declaration order. Disconnect all listeners while their scene still lives.
struct ProjectCombat {
    ProjectCombat(scene::Scene& scene, const ProjectRuntime& runtime);
    void replaceDefinitions(const ProjectRuntime& runtime);
    AbilitySystem abilities;
    CombatSystem damage;
    HitboxSystem hitboxes;
    std::unique_ptr<ProjectActors> actors;
};
} // namespace obskur::rpg
