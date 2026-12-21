// Regional schedules use stable record IDs. Only the active stop owns an entity.
#include "app/engine_schedules.hpp"

#include "app/engine.hpp"
#include "core/log.hpp"
#include "rpg/ai/pathfinding.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/party/party.hpp"
#include "rpg/shops/shops.hpp"
#include "rpg/state/regions.hpp"
#include "rpg/state/reputation.hpp"
#include "sim/anim/animator.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <vector>

namespace obskur {
namespace {
struct AtStop {
    std::string spawn, activity;
};

void reconcile(Engine& engine, scene::MapInstance& map, const rpg::NpcDef& def,
               const rpg::Stop& stop, const std::vector<entt::entity>& copies, bool recruited) {
    auto& reg = engine.scene().registry();
    const auto target = !recruited && stop.map == engine.tiledMap()->path
                            ? engine.spawnPoint(stop.spawn)
                            : std::nullopt;
    entt::entity actor = entt::null;
    for (const auto e : copies) {
        if (target && actor == entt::null)
            actor = e;
        else
            reg.destroy(e);
    }
    if (!target) return;
    if (actor == entt::null) {
        const auto prefab = engine.assets().loadNow<scene::Prefab>(def.travelPrefab);
        if (!prefab.ready() || !rpg::validTravelPrefab(*prefab)) {
            log::warn("invalid travel prefab {} for {}", def.travelPrefab, def.id);
            return;
        }
        actor = scene::instantiate(engine.scene(), *prefab, *target, {.assets = &engine.assets()});
        reg.get<rpg::Npc>(actor).def = def.id;
        reg.emplace_or_replace<scene::Name>(actor, def.id);
        map.entities.push_back(actor);
    }
    auto& at = reg.get_or_emplace<AtStop>(actor);
    if (at.spawn == stop.spawn && at.activity == stop.activity) return;
    engine.scene().teleport(actor, *target);
    if (auto* anim = reg.try_get<anim::Animator>(actor)) anim->play(stop.activity);
    at = {stop.spawn, stop.activity};
}
} // namespace

void syncRegionalNpcs(Engine& engine, scene::MapInstance& map) {
    const int hour = int(engine.scene().environment().timeOfDay);
    if (!engine.tiledMap() || hour < 0 || hour >= 24) return;
    auto& reg = engine.scene().registry();
    std::map<std::string, std::vector<entt::entity>> copies;
    std::set<std::string> recruited;
    for (const auto [e, npc, member] : reg.view<rpg::Npc, rpg::PartyMember>().each())
        recruited.insert(npc.def);
    for (const auto e : map.entities) {
        if (!reg.valid(e) || reg.all_of<rpg::PartyMember>(e)) continue;
        if (const auto* npc = reg.try_get<rpg::Npc>(e)) copies[npc->def].push_back(e);
    }
    for (const auto& id : engine.records().ids<rpg::NpcDef>()) {
        const auto* def = engine.records().find<rpg::NpcDef>(id);
        if (!def || def->travelPrefab.empty()) continue;
        const auto stops = rpg::itinerary(def->schedule);
        if (!stops) continue;
        reconcile(engine, map, *def, (*stops)[static_cast<std::size_t>(hour)], copies[id],
                  recruited.contains(id) ||
                      (engine.reputation() && !engine.reputation()->present(engine.world(), id)));
    }
    std::erase_if(map.entities, [&](entt::entity e) { return !reg.valid(e); });
}

bool Engine::changeStanding(std::string_view faction, std::int64_t delta) {
    const auto rep = reputation_;
    if (!rep) return false;
    auto& reg = scene().registry();
    std::vector<std::pair<entt::entity, std::string_view>> before;
    for (auto [e, member] : reg.view<rpg::PartyMember>().each())
        before.emplace_back(e, rep->reaction(world_, member.key));
    if (!rep->change(world_, faction, delta)) return false;
    for (const auto& [e, line] : before) {
        if (!reg.valid(e) || !reg.all_of<rpg::PartyMember>(e)) continue;
        const auto now = rep->reaction(world_, reg.get<rpg::PartyMember>(e).key);
        if (now != line && !now.empty()) bark(e, now);
    }
    // An Ink choice may still be talking to the visitor who is about to leave.
    standingsChanged_ = true;
    return true;
}

void Engine::updateSchedules(bool arrival) {
    syncRegionalNpcs(*this, mapInstance_);
    auto& reg = scene().registry();
    const int hour = int(scene().environment().timeOfDay);
    for (auto [actor, npc, t] : reg.view<rpg::Npc, scene::Transform>().each()) {
        auto* def = records().find<rpg::NpcDef>(npc.def);
        if (!def || !def->travelPrefab.empty() || def->schedule.empty()) continue;
        auto at = rpg::appointment(def->schedule, hour);
        if (!at) continue;
        auto target = spawnPoint(at->spawn);
        if (!target) continue;
        if (arrival)
            scene().teleport(actor, *target);
        else {
            auto grid = rpg::NavGrid::build(scene().map(), {}, {});
            auto from = grid.locate({t.x, t.y, t.z}), to = grid.locate(*target);
            if (!from || !to) continue;
            auto route = rpg::findPath(grid, *from, *to);
            if (!route) continue;
            auto names = scene().systems().names(scene::Phase::Gameplay);
            if (std::find(names.begin(), names.end(), "steering") == names.end())
                rpg::addSteering(scene());
            route->points.push_back(*target);
            rpg::setPath(reg.get_or_emplace<rpg::NavMover>(actor), std::move(route->points));
        }
        if (auto* anim = reg.try_get<anim::Animator>(actor)) anim->play(at->activity);
    }
}
} // namespace obskur
