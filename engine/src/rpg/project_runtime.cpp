#include "rpg/project_runtime.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/items/crafting.hpp"
#include "rpg/items/items.hpp"
#include "rpg/shops/shops.hpp"
#include "rpg/state/reputation.hpp"
#include "rpg/state/world_state.hpp"
#include "rpg/stats/skills.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"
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
    runtime.systems = systems;
    for (const auto& id : records.ids<ShopDef>()) {
        const auto& shop = *records.find<ShopDef>(id);
        if (!validPriceModifier(shop)) {
            error = "invalid price modifier for " + id;
            return std::nullopt;
        }
        if (!systems.reputation && shop.priceFlag.starts_with(Reputation::prefix)) {
            error = id + ".priceFlag requires systems.reputation";
            return std::nullopt;
        }
    }
    if (systems.reputation) {
        auto rep = Reputation::build(records, error);
        if (!rep) return std::nullopt;
        runtime.reputation = std::make_shared<Reputation>(std::move(*rep));
    }
    std::vector<std::string> issues;
    if (systems.stats) {
        auto sheet = StatSheet::fromRecords(records, &issues);
        if (!sheet || !sheet->size()) {
            error = "systems.stats: ";
            error += issues.empty() ? "requires at least one stat in data/stats" : issues.front();
            return std::nullopt;
        }
        runtime.stats = std::make_shared<StatSheet>(std::move(*sheet));
    }
    if (systems.skills) {
        std::vector<SkillDef> defs;
        for (const auto& id : records.ids<SkillDef>()) defs.push_back(*records.find<SkillDef>(id));
        auto tree = SkillTree::build(defs, *runtime.stats, error);
        if (!tree) {
            error = "systems.skills: " + error;
            return std::nullopt;
        }
        runtime.skills = std::make_shared<SkillTree>(std::move(*tree));
    }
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
    if (systems.actors || systems.crafting) {
        auto items =
            ItemLibrary::fromRecords(records, runtime.stats.get(), runtime.statuses.get(), &issues);
        if (!items) {
            error = systems.actors ? "systems.actors: " : "systems.crafting: ";
            error += issues.empty() ? "invalid items" : issues.front();
            return std::nullopt;
        }
        runtime.items = std::make_shared<ItemLibrary>(std::move(*items));
    }
    if (systems.crafting) {
        auto library = Crafting::build(records, runtime.items, error);
        if (!library) return std::nullopt;
        runtime.crafting = std::make_shared<Crafting>(std::move(*library));
    }
    if (systems.actors) {
        const auto fail = [&](std::string reason) -> std::optional<ProjectRuntime> {
            error = "systems.actors: " + reason;
            return std::nullopt;
        };
        auto brains = BrainLibrary::fromRecords(records, &issues);
        if (!brains) return fail(issues.empty() ? "invalid brains" : issues.front());
        for (const auto& id : records.ids<BrainDef>())
            for (const auto& attack : brains->find(id)->attacks)
                if (!runtime.abilities->find(attack.ability))
                    return fail(id + ": unknown ability " + attack.ability);
        auto enemies = EnemyLibrary::fromRecords(records, &issues);
        if (!enemies) return fail(issues.empty() ? "invalid enemies" : issues.front());
        for (const auto& id : records.ids<EnemyDef>()) {
            const auto& enemy = *enemies->enemy(id);
            const auto& def = enemy.def;
            if (!records.find<FactionDef>(def.faction))
                return fail(id + ": unknown faction " + def.faction);
            if (!def.brain.empty() && !brains->find(def.brain))
                return fail(id + ": unknown brain " + def.brain);
            if (!enemy.phases.empty() && (!def.boss || def.brain.empty()))
                return fail(id + ": phases require a boss with a brain");
            for (const auto& phase : enemy.phases)
                if (!brains->find(phase.brain))
                    return fail(id + ": unknown phase brain " + phase.brain);
            for (const auto& stat : enemy.stats)
                if (runtime.stats->index(stat.first) == StatSheet::kNone)
                    return fail(id + ": unknown stat " + stat.first);
            if (def.healthStat != runtime.damage->def().healthStat)
                return fail(id + ": healthStat must match combat.rules");
            if (!def.loot.empty() && !runtime.items->loot(def.loot))
                return fail(id + ": unknown loot " + def.loot);
        }
        runtime.brains = std::make_shared<BrainLibrary>(std::move(*brains));
        runtime.enemies = std::make_shared<EnemyLibrary>(std::move(*enemies));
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

namespace {
void teach(entt::registry& reg, entt::entity actor, const BrainLibrary& library,
           std::string_view id) {
    const auto* brain = library.find(id);
    if (!brain || brain->attacks.empty()) return;
    auto& abilities = reg.get_or_emplace<Abilities>(actor);
    auto known = splitList(abilities.known);
    for (const auto& attack : brain->attacks) {
        if (std::ranges::find(known, attack.ability) != known.end()) continue;
        if (!abilities.known.empty()) abilities.known += " ";
        abilities.known += attack.ability;
        known.push_back(attack.ability);
    }
    (void)reg.get_or_emplace<Attacker>(actor);
}
} // namespace

ProjectActors::ProjectActors(scene::Scene& owner, const ProjectRuntime& runtime,
                             AbilitySystem& abilities, WorldState& world)
    : state(world),
      scene(owner),
      definitions(runtime),
      perception(owner, runtime.factions),
      brains(owner, runtime.brains, nullptr, &abilities),
      enemies(owner, runtime.enemies, runtime.stats, runtime.items, &world),
      party(owner) {
    addSteering(owner);
    enemies.configureActor = [this](entt::entity actor, const EnemyLibrary::Enemy& enemy) {
        auto& reg = scene.registry();
        if (definitions.statuses)
            (void)reg.get_or_emplace<Statuses>(actor,
                                               Statuses{StatusEffects(definitions.statuses)});
        teach(reg, actor, *definitions.brains, enemy.def.brain);
        for (const auto& phase : enemy.phases) teach(reg, actor, *definitions.brains, phase.brain);
    };
    enemies.partyLevel = [this] {
        auto& reg = scene.registry();
        const auto* stats =
            reg.valid(party.leader()) ? reg.try_get<Stats>(party.leader()) : nullptr;
        return stats ? stats->block.level() : 1;
    };
}

ProjectActors::~ProjectActors() {
    scene.systems().remove("followers");
    scene.systems().remove("steering");
}

void ProjectActors::rebuild(std::vector<world::WallSegment> walls) {
    auto& reg = scene.registry();
    party.refresh();
    std::vector<entt::entity> joining;
    for (auto e : reg.view<PartyMember>())
        if (!party.contains(e)) joining.push_back(e);
    std::sort(joining.begin(), joining.end());
    for (auto e : joining) party.join(e);
    for (auto e : party.members()) {
        auto& member = reg.get<PartyMember>(e);
        if (const auto* id = reg.try_get<scene::PersistentId>(e); id && id->map != 0) {
            if (member.key.empty())
                member.key = std::to_string(id->map) + "/" + std::to_string(id->object);
            // The party owns this actor now, even when saving before the first warp.
            state.takeFromMap(reg, e);
        }
        if (member.key.empty() && e == party.leader()) member.key = "player";
        (void)reg.get_or_emplace<Stats>(e, Stats{StatBlock(definitions.stats)});
        if (definitions.statuses)
            (void)reg.get_or_emplace<Statuses>(e, Statuses{StatusEffects(definitions.statuses)});
        if (!reg.all_of<Faction>(e)) {
            if (const auto* leader = reg.try_get<Faction>(party.leader()))
                reg.emplace<Faction>(e, Faction{leader->id});
        }
        if (auto* brain = reg.try_get<Brain>(e)) {
            teach(reg, e, *definitions.brains, brain->def);
            (void)reg.get_or_emplace<Perception>(e);
            brain->state.clear();
            brain->moving = false;
            brain->hasHome = false;
        }
        if (auto* mover = reg.try_get<NavMover>(e)) clearPath(*mover);
        if (auto* p = reg.try_get<Perception>(e)) {
            p->target = entt::null;
            p->sees = p->hasLastKnown = p->alerted = p->heard = false;
        }
    }
    brains.setGrid(std::make_shared<NavGrid>(NavGrid::build(scene.map(), walls, {})));
    perception.setColliders(std::move(walls));
}

void ProjectCombat::replaceDefinitions(const ProjectRuntime& runtime) {
    // Keep listener addresses, pending events, party roles and the current map intact.
    abilities.library_ = runtime.abilities;
    abilities.factions_ = runtime.factions;
    damage.rules_ = *runtime.damage;
    hitboxes.factions_ = runtime.factions;
    if (actors) {
        actors->definitions = runtime;
        actors->perception.factions_ = runtime.factions;
        actors->brains.library_ = runtime.brains;
        actors->enemies.library_ = runtime.enemies;
        actors->enemies.sheet_ = runtime.stats;
        actors->enemies.items_ = runtime.items;
    }
}

ProjectCombat::ProjectCombat(scene::Scene& scene, const ProjectRuntime& runtime)
    : abilities(scene, runtime.abilities, runtime.factions),
      damage(scene, *runtime.damage),
      hitboxes(scene, runtime.factions) {}
} // namespace obskur::rpg
