#pragma once

#include <cstdint>
#include <glm/vec3.hpp>
#include <map>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string>
#include <vector>

namespace obskur {
class Engine;
namespace rpg {
struct ProjectRuntime;
class WorldState;
} // namespace rpg
namespace world {
struct TiledMap;
}
namespace scene {
struct MapSpawnDesc;
}

struct Survivor {
    std::string enemy;
    glm::vec3 position;
    int level, phase;
    double health;
};
struct EncounterSave {
    float wait;
    std::vector<Survivor> alive;
};
using Encounters = std::map<std::uint32_t, EncounterSave>;

nlohmann::json saveEncounters(Engine& engine);
std::optional<Encounters> decodeEncounters(const nlohmann::json& rows, const world::TiledMap& map,
                                           const scene::MapSpawnDesc& desc,
                                           const rpg::WorldState& state,
                                           const rpg::ProjectRuntime& runtime);
void restoreEncounters(Engine& engine, const Encounters& encounters);
} // namespace obskur
