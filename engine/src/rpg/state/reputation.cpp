#include "rpg/state/reputation.hpp"

#include "rpg/combat/hitboxes.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/quests/quests.hpp"
#include "rpg/shops/shops.hpp"
#include "rpg/state/regions.hpp"
#include "rpg/state/world_state.hpp"

#include <algorithm>
#include <cmath>

namespace obskur::rpg {
namespace {
constexpr std::string_view scorePrefix = "modules.reputation.score.";
constexpr std::string_view flagPrefix = "modules.reputation.met.";
std::string scoreKey(std::string_view id) {
    return std::string(scorePrefix) + std::string(id);
}
std::string flagKey(const StandingRule& rule) {
    return std::string(flagPrefix) + rule.id;
}
bool met(const WorldState& world, const StandingRule& rule) {
    return world.integer(scoreKey(rule.faction)) >= static_cast<int>(rule.minimum);
}
} // namespace

std::optional<Reputation> Reputation::build(const data::Records& records, std::string& why) {
    auto fail = [&](std::string reason) -> std::optional<Reputation> {
        why = "systems.reputation: " + reason;
        return std::nullopt;
    };
    Reputation result;
    for (const auto& id : records.ids<FactionDef>()) result.factions_.insert(id);
    if (result.factions_.empty()) return fail("requires data/factions");
    for (const auto& id : records.ids<StandingRule>()) {
        const auto& rule = *records.find<StandingRule>(id);
        if (id.empty() || id.find_first_of(" \t\n\r;,") != std::string::npos)
            return fail("invalid rule ID " + id);
        if (!result.factions_.contains(rule.faction))
            return fail(id + ": unknown faction " + rule.faction);
        if (!(rule.minimum >= -100 && rule.minimum <= 100) ||
            std::floor(rule.minimum) != rule.minimum)
            return fail(id + ": minimum must be an integer in [-100,100]");
        if (!rule.companion.empty()) {
            if (rule.approval.empty() || rule.objection.empty())
                return fail(id + ": companion needs approval and objection");
            if (!result.companions_.emplace(rule.companion, id).second)
                return fail(id + ": duplicate companion " + rule.companion);
        } else if (!rule.approval.empty() || !rule.objection.empty()) {
            return fail(id + ": missing companion key");
        }
        if (!rule.visitor.empty()) {
            const auto* npc = records.find<NpcDef>(rule.visitor);
            if (!npc || npc->travelPrefab.empty() || !itinerary(npc->schedule))
                return fail(id + ": expected regional visitor " + rule.visitor);
            if (!result.visitors_.emplace(rule.visitor, id).second)
                return fail(id + ": duplicate visitor " + rule.visitor);
        }
        result.rules_.emplace(id, rule);
    }
    auto unknown = [&](std::string_view key) {
        return key.starts_with(prefix) && (!key.starts_with(flagPrefix) ||
                                           !result.rules_.contains(key.substr(flagPrefix.size())));
    };
    for (const auto& id : records.ids<ShopDef>()) {
        const auto& shop = *records.find<ShopDef>(id);
        if (unknown(shop.priceFlag)) return fail(id + ": unknown condition " + shop.priceFlag);
        auto lines = parseStock(shop.stock);
        if (!lines) return fail("invalid shop stock " + id);
        for (const auto& line : *lines)
            if (unknown(line.flag)) return fail(id + ": unknown condition " + line.flag);
    }
    for (const auto& id : records.ids<QuestStageDef>()) {
        for (const auto& objective : parseObjectives(records.find<QuestStageDef>(id)->objectives))
            if (objective.kind == ObjectiveKind::Flag && unknown(objective.target))
                return fail(id + ": unknown condition " + objective.target);
    }
    return result;
}

bool Reputation::hasState(const WorldState& world) {
    const auto it = world.values().lower_bound(prefix);
    return it != world.values().end() && it->first.starts_with(prefix);
}

bool Reputation::compatible(const WorldState& world) const {
    const auto& values = world.values();
    for (auto it = values.lower_bound(prefix); it != values.end() && it->first.starts_with(prefix);
         ++it) {
        const std::string_view key = it->first;
        if (key.starts_with(scorePrefix)) {
            if (!standing(world, key.substr(scorePrefix.size()))) return false;
        } else if (key.starts_with(flagPrefix)) {
            auto rule = rules_.find(key.substr(flagPrefix.size()));
            auto* flag = std::get_if<bool>(&it->second);
            if (rule == rules_.end() || !flag || *flag != met(world, rule->second)) return false;
        } else
            return false;
    }
    return true;
}

void Reputation::initialize(WorldState& world) const {
    for (const auto& [id, rule] : rules_) world.setFlag(flagKey(rule), met(world, rule));
}

std::optional<int> Reputation::standing(const WorldState& world, std::string_view faction) const {
    if (!factions_.contains(faction)) return {};
    auto value = world.get(scoreKey(faction));
    if (!value) return 0;
    const auto* n = std::get_if<std::int64_t>(&*value);
    if (!n || *n < -100 || *n > 100) return {};
    return static_cast<int>(*n);
}

bool Reputation::change(WorldState& world, std::string_view faction, std::int64_t delta) const {
    const auto before = standing(world, faction);
    if (!before || !compatible(world)) return false;
    const auto after = *before + std::clamp<std::int64_t>(delta, -100 - *before, 100 - *before);
    if (after == *before) return true;
    world.set(scoreKey(faction), after);
    initialize(world);
    return true;
}

bool Reputation::present(const WorldState& world, std::string_view npc) const {
    auto it = visitors_.find(npc);
    return it == visitors_.end() || met(world, rules_.at(it->second));
}

std::string_view Reputation::reaction(const WorldState& world, std::string_view companion) const {
    auto it = companions_.find(companion);
    if (it == companions_.end()) return {};
    const auto& rule = rules_.at(it->second);
    return met(world, rule) ? rule.approval : rule.objection;
}
} // namespace obskur::rpg
