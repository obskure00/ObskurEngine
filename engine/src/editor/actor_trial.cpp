#include "editor/actor_trial.hpp"

#include "rpg/combat/attack_intent.hpp"
#include "rpg/items/items.hpp"
#include "rpg/project_runtime.hpp"
#include "rpg/state/world_state.hpp"
#include "sim/data/record_db.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/tile_map.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace obskur::editor {
namespace {
using Entry = rpg::ItemLibrary::LootEntry;

struct Estimate {
    struct Odds {
        double chance = 0, mean = 0;
    };
    std::map<std::string, Odds> items;
    // Upper bounds for one roll of this table, including descendants.
    double work = 0, units = 0;
};

struct DropModel {
    const rpg::ItemLibrary& library;
    int level;
    std::map<std::string, Estimate> cache;

    // ItemLibrary already checked references and cycles. Each weighted pick
    // selects one branch. Independent rolls multiply the probability of missing.
    const Estimate* predict(const std::string& id, int depth = 0) {
        if (depth > 32) return nullptr;
        if (auto it = cache.find(id); it != cache.end()) return &it->second;
        const auto* table = library.loot(id);
        if (!table) return nullptr;
        Estimate result;
        const auto count = [](const Entry& e) { return (double(e.minCount) + e.maxCount) * 0.5; };
        for (const auto& e : table->guaranteed) {
            auto& item = result.items[e.id];
            item.chance = 1;
            item.mean += count(e);
            result.units += e.maxCount;
            ++result.work;
        }
        auto eligible = [&](const Entry& e) { return e.minLevel <= level && level <= e.maxLevel; };
        double weight = 0;
        for (const auto& e : table->entries)
            if (eligible(e)) weight += e.weight;
        if (weight > std::numeric_limits<std::uint32_t>::max()) return nullptr;
        const auto rolls = table->def.rolls;
        if (weight > 0 && rolls > 0) {
            double maxWork = 0, maxUnits = 0;
            Estimate pick;
            for (const auto& e : table->entries) {
                if (!eligible(e)) continue;
                double p = e.weight / weight;
                if (e.kind == Entry::Kind::Item) {
                    auto& item = pick.items[e.id];
                    item.chance += p;
                    item.mean += p * count(e);
                    maxUnits = std::max(maxUnits, double(e.maxCount));
                } else if (e.kind == Entry::Kind::Table) {
                    const auto* child = predict(e.id, depth + 1);
                    if (!child) return nullptr;
                    maxWork = std::max(maxWork, child->work);
                    maxUnits = std::max(maxUnits, child->units);
                    for (const auto& [key, odds] : child->items) {
                        pick.items[key].chance += p * odds.chance;
                        pick.items[key].mean += p * odds.mean;
                    }
                }
            }
            result.work += rolls * (double(table->entries.size()) + maxWork);
            result.units += rolls * maxUnits;
            for (const auto& [key, odds] : pick.items) {
                auto& item = result.items[key];
                item.chance =
                    1 - (1 - item.chance) * std::pow(std::max(0.0, 1 - odds.chance), rolls);
                item.mean += rolls * odds.mean;
            }
        }
        if (result.units > std::numeric_limits<int>::max()) return nullptr;
        return &cache.emplace(id, std::move(result)).first->second;
    }
};

bool drops(const rpg::ItemLibrary& library, int level, ActorTrial& out, Rng rng) {
    if (out.table.empty()) return true;
    DropModel model{library, level, {}};
    const auto* estimate = model.predict(out.table);
    if (!estimate || estimate->work * out.setup.samples > 4'000'000) return false;
    std::map<std::string, std::size_t> index;
    for (const auto& [id, odds] : estimate->items) {
        index[id] = out.drops.size();
        out.drops.push_back({id, odds.chance, odds.mean});
    }
    for (int i = 0; i < out.setup.samples; ++i) {
        for (const auto& stack : library.roll(out.table, rng, level)) {
            auto& row = out.drops[index.at(stack.item)];
            ++row.observed;
            row.units += stack.count;
        }
    }
    return true;
}

struct Trace {
    std::vector<std::string> states;
    void change(const rpg::BrainChanged& event) { states.push_back(event.to); }
};
} // namespace

std::optional<ActorTrial> runActorTrial(data::RecordDb& db, const ActorSetup& setup,
                                        std::string& error) {
    error.clear();
    auto fail = [&](std::string why) -> std::optional<ActorTrial> {
        error = std::move(why);
        return std::nullopt;
    };
    if (setup.samples < 1 || setup.samples > 10000 || setup.health < 1 || setup.health > 100 ||
        setup.level < 1 || setup.level > 99 || setup.distance < 8 || setup.distance > 104 ||
        setup.seed < 0)
        return fail("Trial settings are outside the allowed range");
    auto records = db.snapshot();
    if (!records) return fail("Fix database validation errors before running the trial.");
    auto runtime = rpg::ProjectRuntime::build(
        {.stats = true, .statuses = true, .combat = true, .actors = true}, *records, error);
    if (!runtime) return std::nullopt;
    auto* def = runtime->enemies->enemy(setup.enemy);
    if (!def || def->def.brain.empty()) return fail("Choose an enemy with a brain");
    if (!records->find<rpg::FactionDef>(setup.faction)) return fail("Choose a target faction");

    rpg::StatBlock target(runtime->stats);
    if (setup.character.empty())
        target.setLevel(setup.level);
    else {
        auto progression = rpg::Progression::fromClass(*records, setup.character, &error);
        if (!progression) return std::nullopt;
        if (setup.level > progression->maxLevel) return fail("Target exceeds the class level cap");
        for (const auto& growth : progression->growth)
            if (!target.has(growth.first)) return fail("Unknown growth stat " + growth.first);
        for (int level = 2; level <= setup.level; ++level)
            target.addExperience(progression->toReach(level), *progression);
    }
    if (!setup.equipment.empty()) {
        const auto* gear = runtime->items->item(setup.equipment);
        if (!gear || gear->def.slot.empty()) return fail("Choose equipment with a slot");
        for (const auto& mod : gear->modifiers)
            if (!target.addModifier(mod)) return fail("Unknown equipment stat " + mod.stat);
    }

    ActorTrial out;
    out.setup = setup;
    Rng seed(static_cast<std::uint64_t>(setup.seed));
    Trace trace;
    rpg::WorldState world;
    scene::Scene arena;
    arena.rng() = seed.fork(1);
    arena.setMap(world::TileMap({.size = {16, 16}}));
    rpg::ProjectCombat combat(arena, *runtime);
    rpg::ProjectActors actors(arena, *runtime, combat.abilities, world);
    auto& reg = arena.registry();
    const auto caster = actors.enemies.spawn(setup.enemy, {48, 48, 0});
    auto& source = reg.get<rpg::Stats>(caster).block;
    const auto& hp = def->def.healthStat;
    source.setCurrent(hp, source.get(hp) * setup.health / 100.0);
    arena.events().sink<rpg::BrainChanged>().connect<&Trace::change>(trace);
    // Let the actual boss system select the phase before presenting a target.
    constexpr float step = 1.0f / 60;
    arena.step(step);
    const auto dummy = arena.spawn({48 + float(setup.distance), 48, 0});
    reg.emplace<physics::Body>(dummy).dynamic = false;
    reg.emplace<rpg::Faction>(dummy, setup.faction);
    reg.emplace<rpg::Hurtbox>(dummy);
    reg.get<rpg::Perception>(caster).facing = {1, 0};
    for (int tick = 0; tick < 4 && !reg.all_of<rpg::AttackIntent>(caster); ++tick) arena.step(step);
    arena.events().sink<rpg::BrainChanged>().disconnect<&Trace::change>(trace);
    const auto* mark = reg.try_get<rpg::AttackIntent>(caster);
    if (!mark)
        return fail("No marked attack. Check hostility, attack range, costs and brain state.");
    out.transitions = std::move(trace.states);
    out.brain = mark->brain;
    if (const auto* boss = reg.try_get<rpg::Boss>(caster)) out.phase = boss->phase;
    out.ability = reg.get<rpg::Brain>(caster).ability;
    const auto& action = runtime->abilities->find(out.ability)->def;
    out.startup = action.startup;
    out.active = action.active;
    out.recovery = action.recovery;
    out.clip = action.clip;
    out.projectile = mark->projectile;
    out.area = mark->area;
    out.offset = mark->center.x - mark->origin.x;
    out.radius = mark->radius;
    out.projectileRadius = mark->projectileRadius;
    const auto* projectile =
        mark->projectile ? runtime->abilities->projectile(action.projectile) : nullptr;
    out.power = static_cast<float>(projectile ? projectile->power : action.power);
    out.element = projectile ? projectile->element : action.element;

    const auto& rules = *runtime->damage;
    out.formula = rules.def().formula;
    const auto prediction = rules.forecast(&source, &target, out.power, out.element);
    out.attack = prediction.normal.attack;
    out.defence = prediction.normal.defence;
    out.resist = prediction.normal.resist;
    out.normal = prediction.normal.amount;
    out.critical = prediction.criticalAmount;
    out.chance = prediction.criticalChance;
    out.expected = prediction.mean();
    auto rng = seed.fork(2);
    for (int i = 0; i < setup.samples; ++i) {
        const auto hit = rules.compute(&source, &target, out.power, out.element, rng);
        out.measured += hit.amount;
        if (hit.critical) ++out.crits;
    }
    out.measured /= setup.samples;
    out.table = def->def.loot;
    if (!drops(*runtime->items, def->def.level, out, seed.fork(3)))
        return fail("Loot trial too large. Reduce samples, nesting, rolls or stack sizes.");
    return out;
}
} // namespace obskur::editor
