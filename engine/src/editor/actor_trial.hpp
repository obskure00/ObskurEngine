#pragma once
#include <optional>
#include <string>
#include <vector>

namespace obskur::data {
class RecordDb;
}

namespace obskur::editor {
struct ActorSetup {
    std::string enemy, character, equipment;
    std::string faction = "party";
    int health = 100, level = 1, distance = 16, samples = 1000, seed = 42;
    bool operator==(const ActorSetup&) const = default;
};

struct DropTrial {
    std::string item;
    double chance = 0, mean = 0;
    int observed = 0;
    long long units = 0;
    bool operator==(const DropTrial&) const = default;
};

struct ActorTrial {
    ActorSetup setup;
    std::string brain, ability, clip, formula, element, table;
    std::vector<std::string> transitions;
    std::vector<DropTrial> drops;
    int phase = 0;
    int normal = 0, critical = 0, crits = 0;
    double chance = 0, expected = 0, measured = 0;
    double attack = 0, defence = 0, resist = 0, power = 0;
    double startup = 0, active = 0, recovery = 0;
    float offset = 0, radius = 0, projectileRadius = 0;
    bool projectile = false, area = false;
    bool operator==(const ActorTrial&) const = default;
};

// Preview the first marked cast and sample damage per contact and loot per
// kill. No player systems, data files, scene RNG or saves are modified.
std::optional<ActorTrial> runActorTrial(data::RecordDb& db, const ActorSetup& setup,
                                        std::string& error);
} // namespace obskur::editor
