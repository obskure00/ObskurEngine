#pragma once

// obskur_cook validate and obskur_cook new (ARCHITECTURE.md §16.3, §16.5, roadmap M11.6).
//
// validateProject checks a game project folder without running it:
// - game.json parses, and the start map, spawn, player prefab, environment and start script it
//   names exist (the map parses and has the spawn);
// - every prefab parses. Register engine and game types first so asset fields resolve relative
//   to their prefab. Script.path resolves from the VFS root. Other text with a recognized asset
//   extension can resolve from either location. These checks do not decode the media;
// - every map's object classes have a prefab or are left to the engine (Spawn, Trigger, ...);
// - every Lua script compiles;
// - records under data/<folder>/: JSON objects of records, ids unique in their folder, bases
//   that exist and do not loop; with registered types (a game's own validator), every field and
//   reference too;
// - string tables load cleanly and every key the project refers to exists.
// The engine's built-in assets (when given) are mounted under the project, as obskur_player
// does, so a project may name them.

#include "sim/data/records.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace obskur::cook {

struct ProjectReport {
    std::vector<std::string> reachable{};
    std::vector<std::string> errors;   // "file:line: message"
    std::vector<std::string> warnings; // things that run but look wrong
    int files = 0;                     // files checked
    bool ok() const { return errors.empty(); }
};

ProjectReport validateProject(const std::filesystem::path& project,
                              const std::filesystem::path& engineAssets = {},
                              data::Records* records = nullptr);

// Validate game.json first. Stage new destinations in a sibling directory and publish
// by rename. Existing empty directories are populated in place and may need cleanup
// on copy failure. Retitling reserves game.json.tmp. On failure return false and set *error.
bool newProject(const std::filesystem::path& templateDir, const std::filesystem::path& dest,
                const std::string& title, std::string* error = nullptr);

} // namespace obskur::cook
