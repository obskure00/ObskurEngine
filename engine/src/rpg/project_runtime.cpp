#include "rpg/project_runtime.hpp"
#include <algorithm>
#include <set>

namespace obskur::rpg {
std::optional<ProjectRuntime> ProjectRuntime::build(const ProjectSystems& systems,
                                                    const data::Records& records,
                                                    std::string& error) {
    if (auto why = systems.problem()) {
        error = *why;
        return std::nullopt;
    }
    ProjectRuntime runtime;
    if (!systems.stats) return runtime;
    std::vector<std::string> issues;
    auto sheet = StatSheet::fromRecords(records, &issues);
    if (!sheet || !sheet->size()) {
        error = "systems.stats: ";
        error += issues.empty() ? "requires at least one stat in data/stats" : issues.front();
        return std::nullopt;
    }
    runtime.stats = std::make_shared<StatSheet>(std::move(*sheet));
    if (systems.statuses) {
        auto lib = StatusLibrary::fromRecords(records, *runtime.stats, &issues);
        if (!lib) {
            error = "systems.statuses: ";
            error += issues.empty() ? "invalid status library" : issues.front();
            return std::nullopt;
        }
        runtime.statuses = std::make_shared<StatusLibrary>(std::move(*lib));
    }
    if (systems.combat) {
        const auto fail = [&](std::string reason) -> std::optional<ProjectRuntime> {
            error = "systems.combat: " + reason;
            return std::nullopt;
        };
        if (records.ids<FactionDef>().empty()) return fail("requires data/factions");
        auto factions = FactionTable::fromRecords(records, &issues);
        if (!factions) return fail(issues.empty() ? "invalid factions" : issues.front());
        runtime.factions = std::make_shared<FactionTable>(std::move(*factions));
        if (records.ids<AbilityDef>().empty()) return fail("requires data/abilities");
        auto abilities = AbilityLibrary::fromRecords(records, &issues, runtime.stats.get());
        if (!abilities) return fail(issues.empty() ? "invalid abilities" : issues.front());
        runtime.abilities = std::make_shared<AbilityLibrary>(std::move(*abilities));
        auto checkStatus = [&](const std::string& id, const std::string& effect) {
            if (effect.empty()) return std::string{};
            if (!runtime.statuses) return id + " requires systems.statuses for " + effect;
            if (!runtime.statuses->find(effect)) return id + " refers to unknown status " + effect;
            return std::string{};
        };
        for (const auto& id : records.ids<AbilityDef>()) {
            const auto& def = *records.find<AbilityDef>(id);
            for (const auto& effect : {def.onHit, def.selfStatus})
                if (auto why = checkStatus(id, effect); !why.empty()) return fail(why);
        }
        for (const auto& id : records.ids<ProjectileDef>()) {
            if (auto why = checkStatus(id, records.find<ProjectileDef>(id)->onHit); !why.empty())
                return fail(why);
        }
        std::string why;
        runtime.damage = DamageRules::fromRecords(records, &why);
        if (!runtime.damage) return fail("combat.rules: " + why);
        const auto& health = runtime.damage->def().healthStat;
        const auto index = runtime.stats->index(health);
        if (index == StatSheet::kNone || !runtime.stats->def(index).resource)
            return fail("healthStat requires a resource stat named " + health);
    }
    return runtime;
}

std::optional<std::string> ProjectRuntime::checkBindings(std::string_view known,
                                                         std::string_view bindings) const {
    if (!abilities) return std::nullopt;
    const auto ids = splitList(known);
    for (const auto& id : ids)
        if (!abilities->find(id)) return "Abilities.known: unknown ability " + id;
    const auto slots = splitList(bindings);
    if (slots.size() % 2 != 0) return "Abilities.bindings: missing ability for " + slots.back();
    std::set<std::string> actions;
    for (std::size_t i = 0; i < slots.size(); i += 2) {
        if (!actions.insert(slots[i]).second)
            return "Abilities.bindings: duplicate action " + slots[i];
        if (std::ranges::find(ids, slots[i + 1]) == ids.end())
            return "Abilities.bindings: " + slots[i + 1] + " is missing from Abilities.known";
    }
    return std::nullopt;
}

ProjectCombat::ProjectCombat(scene::Scene& scene, const ProjectRuntime& runtime)
    : abilities(scene, runtime.abilities, runtime.factions),
      damage(scene, *runtime.damage),
      hitboxes(scene, runtime.factions) {}
} // namespace obskur::rpg
