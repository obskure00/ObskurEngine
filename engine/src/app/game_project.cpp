#include "app/game_project.hpp"

#include "app/engine.hpp"
#include "core/log.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#if OBSKUR_SCRIPTING
#include "script/script_host.hpp"
#endif

#include <SDL3/SDL_events.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>

namespace obskur {
namespace {

// A player that cannot start its project quits rather than show an empty window.
void quitPlayer() {
    SDL_Event e{};
    e.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&e);
}

bool readString(const nlohmann::json& j, const char* key, std::string& out, std::string* error) {
    const auto it = j.find(key);
    if (it == j.end()) return true;
    if (!it->is_string()) {
        if (error != nullptr) *error = std::string(key) + ": not a string";
        return false;
    }
    out = it->get<std::string>();
    return true;
}

} // namespace

std::optional<GameManifest> parseManifest(std::string_view json, std::string* error) {
    const nlohmann::json j = nlohmann::json::parse(json, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        if (error != nullptr) *error = "game.json is not a JSON object";
        return std::nullopt;
    }
    GameManifest m;
    for (const auto& [key, out] : {std::pair<const char*, std::string*>{"title", &m.title},
                                   {"version", &m.version},
                                   {"startMap", &m.startMap},
                                   {"startSpawn", &m.startSpawn},
                                   {"player", &m.player},
                                   {"prefabs", &m.prefabs},
                                   {"environment", &m.environment},
                                   {"startScript", &m.startScript}}) {
        if (!readString(j, key, *out, error)) return std::nullopt;
    }
    if (const auto it = j.find("resolution"); it != j.end()) {
        if (!it->is_array() || it->size() != 2 || !(*it)[0].is_number_integer() ||
            !(*it)[1].is_number_integer() || (*it)[0].get<int>() <= 0 || (*it)[1].get<int>() <= 0) {
            if (error != nullptr) *error = "resolution: expected [width, height]";
            return std::nullopt;
        }
        m.resolution = {(*it)[0].get<int>(), (*it)[1].get<int>()};
    }
    if (m.startMap.empty()) {
        if (error != nullptr) *error = "startMap is missing";
        return std::nullopt;
    }
    return m;
}

bool startProject(Engine& engine, const GameManifest& manifest, std::string* error) {
    const auto fail = [&](std::string why) {
        log::error("{}: {}", manifest.title, why);
        if (error != nullptr) *error = std::move(why);
        return false;
    };
    if (!engine.loadMap(manifest.startMap, {.assets = nullptr, .prefabFolder = manifest.prefabs})) {
        return fail(manifest.startMap + ": the map did not load");
    }
    auto& scene = engine.scene();
    auto& reg = scene.registry();
    if (!manifest.environment.empty()) {
        std::string why;
        if (!engine.loadEnvironment(manifest.environment, &why)) return fail(why);
    }

    // The player: the map's PlayerControl entity, else the manifest's prefab at the spawn.
    entt::entity player = entt::null;
    for (const entt::entity e : reg.view<scene::PlayerControl>()) {
        if (player == entt::null || e < player) player = e;
    }
    if (!manifest.startSpawn.empty()) {
        const auto at = engine.spawnPoint(manifest.startSpawn);
        if (!at) return fail(manifest.startMap + ": no spawn named " + manifest.startSpawn);
        if (player == entt::null && !manifest.player.empty()) {
            std::string why;
            player = engine.spawnPrefab(manifest.player, *at, &why);
            if (player == entt::null) return fail(why);
        }
        if (player != entt::null) engine.placeAtSpawn(player, manifest.startSpawn);
    }
    if (player != entt::null) {
        if (!reg.all_of<scene::Name>(player))
            reg.emplace<scene::Name>(player, scene::Name{"player"});
        scene.systems().add(scene::Phase::Gameplay, "player control", scene::playerControl);
        scene.follow(player, {});
    }
    if (!manifest.startScript.empty()) {
#if OBSKUR_SCRIPTING
        const auto code = engine.assets().vfs().readText(manifest.startScript);
        if (!code) return fail(manifest.startScript + ": not found");
        std::string why;
        if (engine.scripts() == nullptr ||
            !engine.scripts()->startChunk(*code, "@" + manifest.startScript, &why)) {
            return fail(manifest.startScript + ": " + why);
        }
#else
        return fail("startScript needs a build with OBSKUR_SCRIPTING");
#endif
    }
    log::info("{} {}: started on {}", manifest.title, manifest.version, manifest.startMap);
    return true;
}

AppDesc playerMain(std::span<char*> args, GameModuleEntry module, std::string defaultProject,
                   std::string engineAssets) {
    std::string project = std::move(defaultProject);
    for (std::size_t i = 1; i < args.size(); ++i) { // args[0] is the program
        const std::string_view a = args[i];
        if (a == "--engine-assets" && i + 1 < args.size()) {
            engineAssets = args[++i];
        } else if (!a.starts_with("--")) {
            project = std::string(a);
        }
    }
    AppDesc desc;
    desc.title = "obskur_player";
    if (project.empty()) {
        log::error("usage: obskur_player <project folder> [--engine-assets DIR]");
        desc.start = [](Engine&) { quitPlayer(); };
        return desc;
    }
    std::string text;
    {
        const std::filesystem::path file = std::filesystem::path(project) / "game.json";
        std::ifstream in(file, std::ios::binary);
        if (!in) {
            log::error("{}: no game.json", project);
            desc.start = [](Engine&) { quitPlayer(); };
            return desc;
        }
        text.assign(std::istreambuf_iterator<char>(in), {});
    }
    std::string why;
    auto manifest = parseManifest(text, &why);
    if (!manifest) {
        log::error("{}/game.json: {}", project, why);
        desc.start = [](Engine&) { quitPlayer(); };
        return desc;
    }
    auto title = std::make_shared<std::string>(manifest->title);
    desc.title = title->c_str();
    desc.render.resolution = manifest->resolution;
    // The engine's built-in assets first, the project over them (later mounts win, §16.1).
    if (!engineAssets.empty()) desc.assets.folders.push_back(engineAssets);
    desc.assets.folders.push_back(project);

    auto moduleState = std::make_shared<GameModule>();
    if (module != nullptr) module(*moduleState);
    desc.start = [m = *manifest, moduleState, title](Engine& engine) {
        if (moduleState->start) moduleState->start(engine);
        std::string error;
        if (!startProject(engine, m, &error)) {
            quitPlayer();
            return;
        }
        if (moduleState->sceneReady) moduleState->sceneReady(engine);
        log::info("obskur_player: {} running{}", m.title,
                  moduleState->start || moduleState->sceneReady
                      ? " with the native module " + moduleState->name
                      : std::string());
    };
    return desc;
}

} // namespace obskur
