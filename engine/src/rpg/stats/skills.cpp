#include "rpg/stats/skills.hpp"

#include <cmath>
#include <sstream>

namespace obskur::rpg {
namespace {
void applySkill(StatBlock& actor, const SkillDef& def) {
    actor.addModifier({def.stat, ModifierKind::Flat, def.bonus,
                       std::string(SkillTree::sourcePrefix) + def.id, -1});
}
} // namespace

std::optional<SkillTree> SkillTree::build(std::span<const SkillDef> defs, const StatSheet& stats,
                                          std::string& error) {
    auto fail = [&](std::string reason) -> std::optional<SkillTree> {
        error = std::move(reason);
        return std::nullopt;
    };
    if (defs.empty()) return fail("requires at least one skill in data/skills");
    SkillTree tree;
    for (const auto& def : defs) {
        if (def.id.empty() || def.id.find_first_of(" \t\r\n\f\v") != std::string::npos)
            return fail("invalid skill ID '" + def.id + "'");
        if (stats.index(def.stat) == StatSheet::kNone)
            return fail(def.id + ": unknown stat " + def.stat);
        if (!(def.bonus > 0) || !std::isfinite(def.bonus))
            return fail(def.id + ": expected positive finite bonus");
        if (!(def.cost >= 1 && def.cost <= std::numeric_limits<int>::max()) ||
            std::floor(def.cost) != def.cost)
            return fail(def.id + ": expected positive integer cost");
        if (!tree.nodes_.emplace(def.id, Node{def, {}}).second)
            return fail("duplicate skill " + def.id);
    }

    std::map<std::string, std::vector<std::string>> children;
    std::map<std::string, std::size_t> pending;
    std::vector<std::string> ready;
    for (auto& [id, node] : tree.nodes_) {
        std::istringstream input(node.def.prerequisites);
        for (std::string parent; input >> parent;) {
            if (!tree.nodes_.contains(parent)) return fail(id + ": unknown prerequisite " + parent);
            if (!node.parents.insert(parent).second)
                return fail(id + ": duplicate prerequisite " + parent);
            children[parent].push_back(id);
        }
        if (node.parents.empty())
            ready.push_back(id);
        else
            pending[id] = node.parents.size();
    }
    while (!ready.empty()) {
        auto id = std::move(ready.back());
        ready.pop_back();
        for (const auto& child : children[id]) {
            if (--pending.at(child) == 0) {
                ready.push_back(child);
                pending.erase(child);
            }
        }
    }
    if (!pending.empty()) return fail("prerequisite cycle blocks " + pending.begin()->first);
    return tree;
}

const SkillDef* SkillTree::find(std::string_view id) const {
    auto it = nodes_.find(id);
    return it == nodes_.end() ? nullptr : &it->second.def;
}

std::optional<int> SkillTree::check(const StatBlock& actor, const Owned& owned) const {
    if (!actor.sheet() || actor.level() < 1) return std::nullopt;
    int points = actor.level() - 1;
    for (const auto& id : owned) {
        auto it = nodes_.find(id);
        if (it == nodes_.end()) return std::nullopt;
        const auto& node = it->second;
        if (!actor.has(node.def.stat) || node.def.cost > points) return std::nullopt;
        for (const auto& parent : node.parents)
            if (!owned.contains(parent)) return std::nullopt;
        points -= static_cast<int>(node.def.cost);
    }
    return points;
}

std::optional<int> SkillTree::inspect(const StatBlock& actor, Owned& owned) const {
    for (const auto& mod : actor.modifiers()) {
        if (!mod.source.starts_with(sourcePrefix)) continue;
        const auto id = mod.source.substr(sourcePrefix.size());
        const auto* def = find(id);
        if (!def || mod.stat != def->stat || mod.kind != ModifierKind::Flat || mod.duration != -1 ||
            mod.value != def->bonus || !owned.insert(id).second)
            return std::nullopt;
    }
    return check(actor, owned);
}

std::optional<int> SkillTree::available(const StatBlock& actor) const {
    Owned owned;
    return inspect(actor, owned);
}

bool SkillTree::learned(const StatBlock& actor, std::string_view id) const {
    Owned owned;
    return inspect(actor, owned) && owned.contains(id);
}

SkillResult SkillTree::learn(StatBlock& actor, std::string_view id) const {
    const auto it = nodes_.find(id);
    if (it == nodes_.end()) return SkillResult::Unknown;
    Owned owned;
    auto points = inspect(actor, owned);
    if (!points || !actor.has(it->second.def.stat)) return SkillResult::InvalidState;
    if (owned.contains(id)) return SkillResult::AlreadyLearned;
    for (const auto& parent : it->second.parents)
        if (!owned.contains(parent)) return SkillResult::MissingPrerequisite;
    if (it->second.def.cost > *points) return SkillResult::InsufficientPoints;
    applySkill(actor, it->second.def);
    return SkillResult::Changed;
}

SkillResult SkillTree::refund(StatBlock& actor, std::string_view id) const {
    const auto* def = find(id);
    if (!def) return SkillResult::Unknown;
    Owned owned;
    if (!inspect(actor, owned)) return SkillResult::InvalidState;
    if (!owned.erase(def->id)) return SkillResult::NotLearned;
    if (!check(actor, owned)) return SkillResult::Required;
    actor.removeSource(std::string(sourcePrefix) + def->id);
    return SkillResult::Changed;
}

bool SkillTree::restore(StatBlock& actor, std::span<const std::string> ids) const {
    Owned owned;
    if (!inspect(actor, owned) || !owned.empty() || ids.size() > nodes_.size()) return false;
    owned.insert(ids.begin(), ids.end());
    if (owned.size() != ids.size() || !check(actor, owned)) return false;
    for (const auto& id : ids) applySkill(actor, nodes_.at(id).def);
    return true;
}
} // namespace obskur::rpg
