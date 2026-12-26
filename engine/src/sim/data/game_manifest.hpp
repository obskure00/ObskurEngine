#pragma once

// game.json, a game project's manifest (ARCHITECTURE.md §16.1, roadmap M11.1). Headless, so
// obskur_cook validate reads it too (M11.6).

#include <glm/vec2.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur {

// Project-owned gameplay systems are opt-in. Existing native modules can
// continue to install their own systems on the scene.
struct ProjectSystems {
    bool stats = false;
    bool statuses = false;
    bool combat = false;
    bool actors = false;
    bool skills = false;
    bool reputation = false;
    bool crafting = false;
    bool usesRecords() const { return stats || reputation || crafting; }
    std::optional<std::string> problem() const;
};

// Unknown top-level keys remain available to game modules.
struct GameManifest {
    std::string title = "Untitled game";
    std::string version = "0.1.0";
    glm::ivec2 resolution{240, 135};
    std::string startMap;              // a Tiled map (virtual path); required
    std::string startSpawn;            // a Spawn object of the map; empty keeps the map's player
    std::string player;                // a prefab spawned there when the map has no player
    std::string prefabs = "prefabs";   // where map entities find <class>.json
    std::string environment;           // an environment preset applied after the map's own
    bool titleScreen = false;
    bool training = false; // retry from the initial snapshot, without save slots
    std::string credits = "Credits";
    std::string startScript;           // a Lua chunk run once the map is up (a cutscene, setup)
    ProjectSystems systems{};
    // Projected world units across the base viewport. Zero keeps one art texel per viewport pixel.
    int worldViewWidth = 0;
    // Native sprite and tile texels per projected world unit. Pivots use texels.
    int artPixelsPerUnit = 1;
    std::uint32_t terrainSeed = 0;
    // Additional Ink functions implemented and bound by a native game module.
    std::vector<std::string> inkExternals{};
};

// Parses game.json; nullopt with the reason in *error for malformed JSON, a wrong type or a
// missing startMap.
std::optional<GameManifest> parseManifest(std::string_view json, std::string* error = nullptr);

} // namespace obskur
