#include "sim/data/game_manifest.hpp"

#include <algorithm>
#include <nlohmann/json.hpp>

namespace obskur {
namespace {

// A single registration drives the manifest allowlist, assignment and dependency checks.
// Standalone game code can still construct ProjectSystems directly and call problem().
struct Feature {
    std::string_view name;
    bool ProjectSystems::*enabled;
    std::string_view dependency;
};
constexpr Feature features[] = {
    {"stats", &ProjectSystems::stats, {}},        {"statuses", &ProjectSystems::statuses, "stats"},
    {"combat", &ProjectSystems::combat, "stats"}, {"actors", &ProjectSystems::actors, "combat"},
    {"skills", &ProjectSystems::skills, "stats"}, {"reputation", &ProjectSystems::reputation, {}},
    {"crafting", &ProjectSystems::crafting, {}},
};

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

std::optional<std::string> ProjectSystems::problem() const {
    for (const auto& feature : features) {
        if (!(this->*feature.enabled) || feature.dependency.empty()) continue;
        const auto* required = std::ranges::find(features, feature.dependency, &Feature::name);
        if (required == std::end(features) || !(this->*required->enabled))
            return "systems." + std::string(feature.name) + " requires systems." +
                   std::string(feature.dependency);
    }
    return std::nullopt;
}

std::optional<GameManifest> parseManifest(std::string_view json, std::string* error) {
    const nlohmann::json j = nlohmann::json::parse(json, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        if (error != nullptr) *error = "game.json is not a JSON object";
        return std::nullopt;
    }
    GameManifest m;
    if (const auto it = j.find("systems"); it != j.end()) {
        if (!it->is_object()) {
            if (error) *error = "systems: expected object";
            return std::nullopt;
        }
        for (const auto& [key, value] : it->items()) {
            const auto* feature = std::ranges::find(features, key, &Feature::name);
            if (feature == std::end(features)) {
                if (error) *error = "systems." + key + ": unknown system";
                return std::nullopt;
            }
            if (!value.is_boolean()) {
                if (error) *error = "systems." + key + ": expected boolean";
                return std::nullopt;
            }
            m.systems.*feature->enabled = value.get<bool>();
        }
        if (auto why = m.systems.problem()) {
            if (error) *error = *why;
            return std::nullopt;
        }
    }
    if (j.contains("titleScreen")) {
        if (!j.at("titleScreen").is_boolean()) {
            if (error) *error = "titleScreen: expected boolean";
            return std::nullopt;
        }
        m.titleScreen = j.at("titleScreen");
    }
    if (j.contains("training")) {
        if (!j.at("training").is_boolean()) {
            if (error) *error = "training: expected boolean";
            return std::nullopt;
        }
        m.training = j.at("training");
        if (m.training && !m.titleScreen) {
            if (error) *error = "training requires titleScreen";
            return std::nullopt;
        }
    }
    if (!readString(j, "credits", m.credits, error)) return std::nullopt;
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
    if (const auto it = j.find("inkExternals"); it != j.end()) {
        if (!it->is_array()) {
            if (error) *error = "inkExternals: expected an array of names";
            return std::nullopt;
        }
        for (const auto& entry : *it) {
            if (!entry.is_string()) {
                if (error) *error = "inkExternals: expected a string";
                return std::nullopt;
            }
            const auto& name = entry.get_ref<const std::string&>();
            if (name.empty() || name.find_first_of(" \t\r\n") != std::string::npos ||
                name.find('\0') != std::string::npos ||
                std::ranges::find(m.inkExternals, name) != m.inkExternals.end()) {
                if (error) *error = "inkExternals: invalid or duplicate name " + name;
                return std::nullopt;
            }
            m.inkExternals.push_back(name);
        }
    }
    if (const auto it = j.find("resolution"); it != j.end()) {
        if (!it->is_array() || it->size() != 2 || !(*it)[0].is_number_integer() ||
            !(*it)[1].is_number_integer() || (*it)[0].get<int>() <= 0 || (*it)[1].get<int>() <= 0) {
            if (error != nullptr) *error = "resolution: expected [width, height]";
            return std::nullopt;
        }
        m.resolution = {(*it)[0].get<int>(), (*it)[1].get<int>()};
    }
    if (const auto it = j.find("worldViewWidth"); it != j.end()) {
        if (!it->is_number_integer() || it->get<double>() < 1 || it->get<double>() > 4096) {
            if (error) *error = "worldViewWidth: expected an integer from 1 to 4096";
            return std::nullopt;
        }
        m.worldViewWidth = it->get<int>();
    }
    if (const auto it = j.find("terrainSeed"); it != j.end()) {
        if (!it->is_number_integer() || it->get<double>() < 0 || it->get<double>() > 4294967295.0) {
            if (error) *error = "terrainSeed: expected an unsigned 32-bit integer";
            return std::nullopt;
        }
        m.terrainSeed = it->get<std::uint32_t>();
    }
    if (const auto it = j.find("artPixelsPerUnit"); it != j.end()) {
        if (!it->is_number_integer() || it->get<double>() < 1 || it->get<double>() > 4) {
            if (error) *error = "artPixelsPerUnit: expected an integer from 1 to 4";
            return std::nullopt;
        }
        m.artPixelsPerUnit = it->get<int>();
    }
    if (m.worldViewWidth * m.artPixelsPerUnit > 4096) {
        if (error) *error = "worldViewWidth * artPixelsPerUnit exceeds 4096";
        return std::nullopt;
    }
    if (m.startMap.empty()) {
        if (error != nullptr) *error = "startMap is missing";
        return std::nullopt;
    }
    return m;
}

} // namespace obskur
