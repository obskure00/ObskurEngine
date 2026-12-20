// obskur_cook: the content pipeline's command-line tool (ARCHITECTURE.md §13, §16.3).
//
//   obskur_cook aseprite [--aseprite PATH] [--check] <file.aseprite | folder>...
//       Exports Aseprite files to the committed PNG + JSON (§13.2). --check exports into a
//       temporary folder and fails if any committed output differs.
//
//   obskur_cook ink [--inklecate PATH] [--check] <file.ink | folder>...
//       Compiles Ink stories with inklecate 1.2.1 into the committed .ink.json next to each
//       (§15.8). Files another story INCLUDEs are compiled with it. --check compiles into a
//       temporary file and fails if any committed JSON differs.
//
//   obskur_cook tiled-project [--project DIR] [--check] <out.tiled-project>
//       Writes the Tiled project whose custom property types come from the engine's reflection
//       (§13.1). --check fails if the file differs from what would be written.
//
//   obskur_cook strings [--out DIR] [--scan DIR]... [--strict] <file.csv | folder>...
//       Checks string tables (§15.13): table problems, empty cells per locale, keys referred to
//       under the --scan folders that no table has (missing) and keys nothing refers to
//       (unused). --out writes one cooked <locale>.json per locale. Fails on table problems and
//       missing keys; --strict also on empty cells.
//
//   obskur_cook validate [--engine-assets DIR | --no-engine-assets] <project>
//       Checks a game project without running it (§16.3): game.json and what it names, maps,
//       prefabs and the files they name, scripts, records and their bases, string keys.
//
//   obskur_cook new [--title TITLE] [--template DIR] <folder>
//       Creates a game project from templates/project (§16.5).

#include "core/local_file.hpp"
#include "core/log.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/items/items.hpp"
#include "rpg/records.hpp"
#include "rpg/save/save.hpp"
#include "sim/data/records.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/tiled_project.hpp"
#include "tools/cook/aseprite_cook.hpp"
#include "tools/cook/ink_cook.hpp"
#include "tools/cook/material_preview.hpp"
#include "tools/cook/strings_cook.hpp"
#include "tools/cook/validate_project.hpp"
#include <charconv>
#include <filesystem>
#include <map>
#include <nlohmann/json.hpp>
#include <set>

#include <fstream>
#include <iterator>

#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace {

int usage() {
    std::fprintf(stderr,
                 "usage: obskur_cook aseprite [--aseprite PATH] [--check] "
                 "<file.aseprite | folder>...\n"
                 "       obskur_cook material <sheet.json> <frame> <new-directory>\n"
                 "       obskur_cook ink [--inklecate PATH] [--check] "
                 "<file.ink | folder>...\n"
                 "       obskur_cook tiled-project [--project DIR] [--check] <out.tiled-project>\n"
                 "       obskur_cook strings [--out DIR] [--scan DIR]... [--strict] "
                 "<file.csv | folder>...\n"
                 "       obskur_cook validate [--engine-assets DIR | --no-engine-assets] "
                 "<project>\n"
                 "       obskur_cook new [--title TITLE] [--template DIR] <folder>\n");
    return 2;
}

int aseprite(int argc, char** argv) {
    obskur::cook::CookOptions options;
    std::vector<std::string> inputs;
    for (int i = 0; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--check") {
            options.check = true;
        } else if (arg == "--aseprite" && i + 1 < argc) {
            options.aseprite = argv[++i];
        } else if (arg.starts_with("--")) {
            return usage();
        } else {
            inputs.emplace_back(arg);
        }
    }
    if (inputs.empty()) return usage();
    int failures = 0;
    int files = 0;
    for (const std::string& input : inputs) {
        for (const auto& file : obskur::cook::findAsepriteFiles(input)) {
            ++files;
            if (!obskur::cook::cookAseprite(file, options)) ++failures;
        }
    }
    if (files == 0) {
        obskur::log::error("cook: no .aseprite files found");
        return 1;
    }
    obskur::log::info("cook: {} file(s), {} failed", files, failures);
    return failures == 0 ? 0 : 1;
}

int ink(int argc, char** argv) {
    obskur::cook::InkCookOptions options;
    std::vector<std::string> inputs;
    for (int i = 0; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--check") {
            options.check = true;
        } else if (arg == "--inklecate" && i + 1 < argc) {
            options.inklecate = argv[++i];
        } else if (arg.starts_with("--")) {
            return usage();
        } else {
            inputs.emplace_back(arg);
        }
    }
    if (inputs.empty()) return usage();
    int failures = 0;
    int files = 0;
    for (const std::string& input : inputs) {
        for (const auto& file : obskur::cook::findInkStories(input)) {
            ++files;
            if (!obskur::cook::cookInk(file, options)) ++failures;
        }
    }
    if (files == 0) {
        obskur::log::error("cook: no .ink files found");
        return 1;
    }
    obskur::log::info("cook: {} stor(ies), {} failed", files, failures);
    return failures == 0 ? 0 : 1;
}

// Project enums are sorted and generated from source, so a --check run is reproducible.
std::string projectTypes(const std::filesystem::path& project) {
    using Json = nlohmann::json;
    namespace fs = std::filesystem;
    obskur::rpg::registerActorTypes();
    obskur::rpg::registerNpcTypes();
    obskur::rpg::registerEnemyTypes();
    obskur::rpg::registerItemTypes();
    auto doc = Json::parse(obskur::scene::tiledProjectJson());
    auto& types = doc["propertyTypes"];
    int id = int(types.size()) + 1;
    std::map<std::string, std::set<std::string>> values;
    for (auto& f : fs::recursive_directory_iterator(project)) {
        if (!f.is_regular_file()) continue;
        auto path = fs::relative(f.path(), project);
        auto file = path.generic_string();
        if (path.extension() == ".tmj") values["Maps"].insert(file);
        if (path.extension() != ".json") continue;
        std::ifstream in(f.path());
        auto data = Json::parse(in, nullptr, false);
        if (data.is_discarded()) continue;
        if (file.starts_with("data/") && data.is_object()) {
            auto folder = (*std::next(path.begin())).string();
            for (auto& [key, record] : data.items()) values["id_" + folder].insert(key);
        }
        if (file.ends_with(".ink.json") && data.contains("root") && data["root"].is_array() &&
            !data["root"].empty()) {
            for (auto& [k, v] : data["root"].back().items())
                if (k != "global decl" && v.is_array()) values["InkKnot"].insert(k);
        }
    }
    for (const auto& [name, entries] : values)
        types.push_back({{"id", id++},
                         {"name", name},
                         {"type", "enum"},
                         {"storageType", "string"},
                         {"values", entries},
                         {"valuesAsFlags", false}});
    auto field = [](std::string name) {
        return Json{{"name", name}, {"type", "string"}, {"value", ""}};
    };
    auto add = [&](std::string name, Json fields) {
        types.push_back({{"id", id++},
                         {"name", name},
                         {"type", "class"},
                         {"color", "#ffba8549"},
                         {"drawFill", true},
                         {"members", fields},
                         {"useAs", {"object", "tile"}}});
    };
    add("Warp", Json::array({field("targetMap"), field("targetSpawn"), field("transition")}));
    add("Spawn", Json::array({field("location")}));
    const std::map<std::string, std::string> enums = {
        {"Npc.def", "id_npcs"},          {"Npc.knot", "InkKnot"},
        {"Pickup.item", "id_items"},     {"Chest.loot", "id_loot"},
        {"Spawner.enemy", "id_enemies"}, {"Spawner.encounter", "id_encounters"}};
    for (auto& type : types) {
        std::string name = type.at("name");
        if (!type.contains("members")) continue;
        for (auto& member : type["members"]) {
            std::string qualified = name + "." + member.at("name").get<std::string>();
            if (auto it = enums.find(qualified); it != enums.end() && values.contains(it->second))
                member["propertyType"] = it->second;
            if (name == "Npc" || name == "Pickup" || name == "Chest" || name == "Spawner" ||
                name == "Sign" || name == "Door")
                member["name"] = qualified;
        }
    }
    return doc.dump(4) + "\n";
}
int tiledProject(int argc, char** argv) {
    bool check = false;
    std::string out, project;
    for (int i = 0; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--project" && i + 1 < argc) {
            project = argv[++i];
        } else if (arg == "--check") {
            check = true;
        } else if (arg.starts_with("--") || !out.empty()) {
            return usage();
        } else {
            out = arg;
        }
    }
    if (out.empty()) return usage();
    obskur::scene::registerEngineTypes();
    if (!project.empty() && !std::filesystem::is_directory(project)) return usage();
    const std::string text =
        project.empty() ? obskur::scene::tiledProjectJson() : projectTypes(project);
    if (check) {
        const auto existing = obskur::readLocalText(out);
        if (!existing) {
            obskur::log::error("cook: cannot read {}", out);
            return 1;
        }
        if (*existing != text) {
            obskur::log::error("cook: {} is out of date (run obskur_cook tiled-project {})", out,
                               out);
            return 1;
        }
        obskur::log::info("cook: {} is up to date", out);
        return 0;
    }
    if (!obskur::rpg::writeAtomic(out, text)) {
        obskur::log::error("cook: cannot write {}", out);
        return 1;
    }
    obskur::log::info("cook: wrote {}", out);
    return 0;
}

int strings(int argc, char** argv) {
    std::string out;
    std::vector<std::string> scan;
    std::vector<std::string> inputs;
    bool strict = false;
    for (int i = 0; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--out" && i + 1 < argc) {
            out = argv[++i];
        } else if (arg == "--scan" && i + 1 < argc) {
            scan.emplace_back(argv[++i]);
        } else if (arg == "--strict") {
            strict = true;
        } else if (arg.starts_with("--")) {
            return usage();
        } else {
            inputs.emplace_back(arg);
        }
    }
    const auto tables = obskur::cook::findStringTables(inputs);
    if (tables.empty()) {
        obskur::log::error("cook: no string tables (.csv) found");
        return 1;
    }
    obskur::data::Strings table;
    const auto report = obskur::cook::checkStrings(table, tables, scan);
    for (const std::string& issue : report.issues) obskur::log::error("{}", issue);
    std::size_t empty = 0;
    for (const auto& [locale, keys] : report.untranslated) {
        for (const std::string& key : keys) {
            if (strict) {
                obskur::log::error("strings: {} has no text for {}", locale, key);
            } else {
                obskur::log::warn("strings: {} has no text for {}", locale, key);
            }
        }
        empty += keys.size();
    }
    for (const auto& [key, refs] : report.missing) {
        for (const std::string& ref : refs) {
            obskur::log::error("{}: missing string key {}", ref, key);
        }
    }
    for (const std::string& key : report.unused) {
        obskur::log::warn("strings: {} is not used", key);
    }
    if (report.ok(strict) && !out.empty() && !obskur::cook::writeCookedStrings(table, out)) {
        obskur::log::error("cook: cannot write the cooked strings to {}", out);
        return 1;
    }
    obskur::log::info("cook: {} table(s), {} key(s), {} locale(s); {} issue(s), {} empty cell(s), "
                      "{} missing key(s), {} unused{}",
                      tables.size(), table.keys().size(), table.locales().size(),
                      report.issues.size(), empty, report.missing.size(), report.unused.size(),
                      report.scanned ? "" : " (nothing scanned)");
    return report.ok(strict) ? 0 : 1;
}

int validate(int argc, char** argv) {
    std::string project;
    std::string engineAssets = OBSKUR_ENGINE_ASSETS;
    for (int i = 0; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--engine-assets" && i + 1 < argc) {
            engineAssets = argv[++i];
        } else if (arg == "--no-engine-assets") {
            engineAssets.clear();
        } else if (arg.starts_with("--") || !project.empty()) {
            return usage();
        } else {
            project = arg;
        }
    }
    if (project.empty()) return usage();
    obskur::scene::registerEngineTypes();
    // The RPG record types (M12), so records are checked field by field.
    obskur::data::Records records;
    obskur::rpg::registerRecords(records);
    const auto report = obskur::cook::validateProject(project, engineAssets, &records);
    for (const auto& info : report.reachable) obskur::log::info("{}", info);
    for (const std::string& w : report.warnings) obskur::log::warn("{}", w);
    for (const std::string& e : report.errors) obskur::log::error("{}", e);
    obskur::log::info("cook: validated {} ({} files): {} error(s), {} warning(s)", project,
                      report.files, report.errors.size(), report.warnings.size());
    return report.ok() ? 0 : 1;
}

int newProject(int argc, char** argv) {
    std::string dest;
    std::string title;
    std::string templateDir = OBSKUR_PROJECT_TEMPLATE;
    for (int i = 0; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--title" && i + 1 < argc) {
            title = argv[++i];
        } else if (arg == "--template" && i + 1 < argc) {
            templateDir = argv[++i];
        } else if (arg.starts_with("--") || !dest.empty()) {
            return usage();
        } else {
            dest = arg;
        }
    }
    if (dest.empty()) return usage();
    std::string error;
    if (!obskur::cook::newProject(templateDir, dest, title, &error)) {
        obskur::log::error("cook: {}", error);
        return 1;
    }
    obskur::log::info("cook: created {} from {}", dest, templateDir);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    const std::string_view command = argv[1];
    if (command == "material") {
        if (argc != 5) return usage();
        const std::string_view input = argv[3];
        std::size_t frame = 0;
        const auto end = input.data() + input.size();
        const auto parsed = std::from_chars(input.data(), end, frame);
        if (parsed.ec != std::errc{} || parsed.ptr != end) return usage();
        const auto error = obskur::cook::materialPreview(argv[2], frame, argv[4]);
        if (error.empty()) return 0;
        obskur::log::error("cook: {}", error);
        return 1;
    }
    if (command == "aseprite") return aseprite(argc - 2, argv + 2);
    if (command == "ink") return ink(argc - 2, argv + 2);
    if (command == "tiled-project") return tiledProject(argc - 2, argv + 2);
    if (command == "strings") return strings(argc - 2, argv + 2);
    if (command == "validate") return validate(argc - 2, argv + 2);
    if (command == "new") return newProject(argc - 2, argv + 2);
    return usage();
}
