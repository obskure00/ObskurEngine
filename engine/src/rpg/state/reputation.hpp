#pragma once

#include "sim/data/records.hpp"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace obskur::rpg {
class WorldState;

// A named inclusive threshold. The companion is a stable PartyMember key. The visitor
// must be a regional NPC so the schedule can remove and later restore one instance.
struct StandingRule {
    std::string id, faction;
    double minimum = 0;
    std::string companion, approval, objection, visitor;
};
OBSKUR_RECORD(StandingRule, id, faction, minimum, companion, approval, objection, visitor)

class Reputation {
public:
    static constexpr std::string_view prefix = "modules.reputation.";
    static std::optional<Reputation> build(const data::Records& records, std::string& why);
    static bool hasState(const WorldState& world);
    // Missing scores are neutral. Reconstruct missing flags on older campaigns.
    bool compatible(const WorldState& world) const;
    void initialize(WorldState& world) const;

    std::optional<int> standing(const WorldState& world, std::string_view faction) const;
    bool change(WorldState& world, std::string_view faction, std::int64_t delta) const;
    bool present(const WorldState& world, std::string_view npc) const;
    std::string_view reaction(const WorldState& world, std::string_view companion) const;

private:
    std::set<std::string, std::less<>> factions_;
    std::map<std::string, StandingRule, std::less<>> rules_;
    std::map<std::string, std::string, std::less<>> companions_, visitors_;
};

} // namespace obskur::rpg
