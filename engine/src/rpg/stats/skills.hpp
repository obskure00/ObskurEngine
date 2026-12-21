#pragma once

#include "rpg/stats/stats.hpp"

#include <map>
#include <set>

namespace obskur::rpg {

struct SkillDef {
    std::string id;
    std::string stat;
    double bonus = 0;
    double cost = 1; // Validate whole points before converting the authored number.
    std::string prerequisites; // Space-separated IDs, all required.
};
OBSKUR_RECORD(SkillDef, id, stat, bonus, cost, prerequisites)

enum class SkillResult {
    Changed,
    Unknown,
    AlreadyLearned,
    MissingPrerequisite,
    NotLearned,
    Required,
    InsufficientPoints,
    InvalidState
};

// The permanent modifiers are the actor's sole ownership ledger. Points follow level,
// so spending, travel and refund never have to synchronize two counters.
class SkillTree {
public:
    static constexpr std::string_view sourcePrefix = "modules.skills/";
    static std::optional<SkillTree> build(std::span<const SkillDef> defs, const StatSheet& stats,
                                          std::string& error);

    const SkillDef* find(std::string_view id) const;
    bool learned(const StatBlock& actor, std::string_view id) const;
    // nullopt if the actor's existing purchases conflict with this tree.
    std::optional<int> available(const StatBlock& actor) const;
    SkillResult learn(StatBlock& actor, std::string_view id) const;
    SkillResult refund(StatBlock& actor, std::string_view id) const;
    // Populate a fresh block. Check the complete set before applying any bonuses.
    bool restore(StatBlock& actor, std::span<const std::string> ids) const;

private:
    struct Node {
        SkillDef def;
        std::set<std::string> parents;
    };
    using Owned = std::set<std::string, std::less<>>;
    std::optional<int> check(const StatBlock& actor, const Owned& owned) const;
    std::optional<int> inspect(const StatBlock& actor, Owned& owned) const;
    std::map<std::string, Node, std::less<>> nodes_;
};

} // namespace obskur::rpg
