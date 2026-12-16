#pragma once

// Game projects (ARCHITECTURE.md §16.1–16.2, roadmap M11.1): a folder with a game.json manifest
// that obskur_player runs with no C++, or with an optional native game module linked into its
// own player build.

#include <obskur/app.hpp>

#include <glm/vec2.hpp>

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace obskur {

class Engine;

// game.json. Unknown keys are kept for later milestones (party, theme, locales, save version).
struct GameManifest {
    std::string title = "Untitled game";
    std::string version = "0.1.0";
    glm::ivec2 resolution{240, 135};
    std::string startMap;              // a Tiled map (virtual path); required
    std::string startSpawn;            // a Spawn object of the map; empty keeps the map's player
    std::string player;                // a prefab spawned there when the map has no player
    std::string prefabs = "prefabs";   // where map entities find <class>.json
    std::string environment;           // an environment preset applied after the map's own
    std::string startScript;           // a Lua chunk run once the map is up (a cutscene, setup)
};

// Parses game.json; nullopt with the reason in *error for malformed JSON, a wrong type or a
// missing startMap.
std::optional<GameManifest> parseManifest(std::string_view json, std::string* error = nullptr);

// What a native game module adds (§16.2): it registers its components with OBSKUR_COMPONENT /
// scene::registerComponent in its entry function, and hooks in here.
struct GameModule {
    std::string name = "game";
    // After the engine exists and before the start map loads.
    std::function<void(Engine&)> start;
    // After the start map loaded and the player is placed: add systems, spawn extra entities.
    std::function<void(Engine&)> sceneReady;
};
using GameModuleEntry = void (*)(GameModule&);

// Loads the project's start map, places the player at the start spawn (spawning the player
// prefab when the map has none), adds the stock player control, follows the player with the
// camera, applies the environment and runs the start script. False, with the reason in *error.
bool startProject(Engine& engine, const GameManifest& manifest, std::string* error = nullptr);

// obskur_player's obskurMain (apps/player): `<project folder> [--engine-assets DIR]`. The
// engine's built-in assets are mounted first and the project over them, so a project overrides
// any built-in file by path. module may be null (the prebuilt player).
AppDesc playerMain(std::span<char*> args, GameModuleEntry module, std::string defaultProject = {},
                   std::string engineAssets = {});

} // namespace obskur
