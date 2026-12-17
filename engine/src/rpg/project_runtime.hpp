#pragma once

// Immutable definitions shared by the party. Both cook and the player run the
// same checks before the scene is modified.
#include "rpg/stats/status.hpp"
#include "sim/data/game_manifest.hpp"

namespace obskur::rpg {
struct ProjectRuntime {
    std::shared_ptr<const StatSheet> stats;
    std::shared_ptr<const StatusLibrary> statuses;

    static std::optional<ProjectRuntime> build(const ProjectSystems& systems,
                                               const data::Records& records, std::string& error);
};
} // namespace obskur::rpg
