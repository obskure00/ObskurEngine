#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::scene {
struct Prefab;
}
namespace obskur::world {
struct TiledMap;
}

namespace obskur::rpg {

// Keep only navigation metadata. No scene entities, textures or tile buffers survive indexing.
struct Exit {
    std::uint32_t object;
    std::string target, spawn;
};
struct Region {
    std::set<std::string> spawns;
    std::vector<Exit> exits;
};
class RouteGraph {
public:
    void index(const world::TiledMap& map);
    const auto& regions() const { return regions_; }
    bool hasSpawn(const std::string& map, const std::string& spawn) const;
    std::set<std::string> reachable(const std::string& from) const;

private:
    std::map<std::string, Region> regions_;
};

bool validTravelPrefab(const scene::Prefab& prefab);

struct Stop {
    std::string map, spawn, activity;
};
// A regional NPC has exactly one stop per hour. Rows may span midnight.
using Itinerary = std::array<Stop, 24>;
std::optional<Itinerary> itinerary(std::string_view schedule);

} // namespace obskur::rpg
