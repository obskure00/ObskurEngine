#include "rpg/state/regions.hpp"

#include "sim/assets/vfs.hpp"
#include "sim/scene/prefab.hpp"
#include "sim/world/tiled_map.hpp"

#include <sstream>
#include <utility>

namespace obskur::rpg {
void RouteGraph::index(const world::TiledMap& map) {
    Region region;
    for (const auto* o : map.objectsIn("Entities")) {
        if (o->cls == "Spawn") region.spawns.insert(o->name);
        if (o->cls != "Warp") continue;
        const auto path = world::propertyText(o->properties, "targetMap");
        const auto target = assets::resolveRelative(map.path, path);
        region.exits.push_back(
            {o->id, target.value_or(""), world::propertyText(o->properties, "targetSpawn")});
    }
    regions_[map.path] = std::move(region);
}

bool RouteGraph::hasSpawn(const std::string& map, const std::string& spawn) const {
    const auto it = regions_.find(map);
    return it != regions_.end() && it->second.spawns.contains(spawn);
}

std::set<std::string> RouteGraph::reachable(const std::string& from) const {
    std::set<std::string> seen;
    std::vector<std::string> pending{from};
    while (!pending.empty()) {
        auto path = std::move(pending.back());
        pending.pop_back();
        const auto it = regions_.find(path);
        if (it == regions_.end() || !seen.insert(path).second) continue;
        for (const auto& edge : it->second.exits)
            if (edge.spawn.empty() || hasSpawn(edge.target, edge.spawn))
                pending.push_back(edge.target);
    }
    return seen;
}

bool validTravelPrefab(const scene::Prefab& prefab) {
    bool npc = false;
    for (const auto& c : prefab.components) {
        if (c.type == "Npc") npc = true;
        if (c.type == "PartyMember" || c.type == "PlayerController" || c.type == "PlayerControl")
            return false;
    }
    return npc;
}

std::optional<Itinerary> itinerary(std::string_view schedule) {
    if (schedule.empty() || schedule.back() == ',') return {};
    Itinerary result;
    std::istringstream rows{std::string(schedule)};
    int assigned = 0;
    for (std::string row; std::getline(rows, row, ',');) {
        std::istringstream in(row);
        int begin, end;
        char dash;
        std::string place, activity, extra;
        if (!(in >> begin >> dash >> end >> place >> activity) || dash != '-' || in >> extra ||
            begin < 0 || begin >= 24 || end < 0 || end > 24 || begin == end)
            return {};
        const auto hash = place.find('#');
        if (hash == std::string::npos || hash + 1 == place.size() || hash != place.rfind('#'))
            return {};
        const auto map = place.substr(0, hash);
        if (!map.ends_with(".tmj") || assets::normalizePath(map) != map) return {};
        for (int h = begin; h < (begin < end ? end : end + 24); ++h) {
            auto& stop = result[static_cast<std::size_t>(h % 24)];
            if (!stop.map.empty()) return {};
            stop = {map, place.substr(hash + 1), activity};
            ++assigned;
        }
    }
    if (assigned != 24) return {};
    return result;
}
} // namespace obskur::rpg
