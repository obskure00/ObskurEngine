#pragma once

#include <entt/entity/fwd.hpp>
#include <set>
#include <string>

namespace obskur {
class Engine;
namespace scene {
struct Prefab;
}
namespace world {
struct TiledMap;
}

// A parked horse is a derived visual, never a second saved actor.
struct HorseVisual {
    entt::entity owner;
};

// Validate an expanded player prefab (root-relative assets) before committing a load.
std::string checkMount(Engine& engine, const scene::Prefab& actor, const world::TiledMap& map,
                       std::set<std::string>& ids);
bool ridingAllowed(const world::TiledMap& map);
bool mountsCanTravel(const entt::registry& registry, const world::TiledMap& to);
void syncMounts(Engine& engine);
void stepMounts(Engine& engine);

} // namespace obskur
