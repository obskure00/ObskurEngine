#include "tools/cook/validate_project.hpp"

#include "sim/assets/vfs.hpp"
#include "sim/data/game_manifest.hpp"
#include "sim/data/strings.hpp"
#include "sim/scene/prefab.hpp"
#include "sim/world/tiled_map.hpp"
#include "tools/cook/strings_cook.hpp"

#if OBSKUR_SCRIPTING
extern "C" {
#include <lauxlib.h>
#include <lua.h>
}
#endif

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <set>

namespace obskur::cook {
namespace {

namespace fs = std::filesystem;

constexpr std::array<std::string_view, 9> kAssetExtensions = {
    ".png", ".json", ".lua", ".wav", ".ogg", ".mp3", ".tmj", ".tsj", ".fnt"};

bool isAssetPath(std::string_view text) {
    return std::any_of(kAssetExtensions.begin(), kAssetExtensions.end(),
                       [&](std::string_view ext) { return text.ends_with(ext); });
}

// Every file under folder (a virtual path) with the extension, recursively, as virtual paths.
std::vector<std::string> walk(const assets::Vfs& vfs, const std::string& folder,
                              std::string_view ext) {
    std::set<std::string> out;
    for (const fs::path& root : vfs.mounts()) {
        std::error_code ec;
        const fs::path dir = root / folder;
        if (!fs::is_directory(dir, ec)) continue;
        for (const auto& e : fs::recursive_directory_iterator(dir, ec)) {
            if (!e.is_regular_file() || e.path().extension() != ext) continue;
            out.insert(fs::relative(e.path(), root, ec).generic_string());
        }
    }
    return {out.begin(), out.end()};
}

// The project's own files only (not the engine's built-ins), recursively.
std::vector<std::string> walkProject(const fs::path& project, std::string_view ext) {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& e : fs::recursive_directory_iterator(project, ec)) {
        if (!e.is_regular_file() || e.path().extension() != ext) continue;
        const std::string rel = fs::relative(e.path(), project, ec).generic_string();
        if (rel.starts_with(".")) continue; // .github and the like
        out.push_back(rel);
    }
    std::sort(out.begin(), out.end());
    return out;
}

int lineOf(std::string_view text, std::string_view needle) {
    const std::size_t at = text.find(needle);
    if (at == std::string_view::npos) return 0;
    return 1 + static_cast<int>(
                   std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(at), '\n'));
}

std::string where(std::string_view file, int line) {
    return line > 0 ? std::format("{}:{}", file, line) : std::string(file);
}

} // namespace

ProjectReport validateProject(const fs::path& project, const fs::path& engineAssets,
                              data::Records* records) {
    ProjectReport report;
    const auto error = [&](std::string_view file, int line, std::string message) {
        report.errors.push_back(std::format("{}: {}", where(file, line), message));
    };
    assets::Vfs vfs;
    if (!engineAssets.empty()) (void)vfs.mount(engineAssets);
    if (!vfs.mount(project)) {
        error(project.generic_string(), 0, "not a folder");
        return report;
    }

    // game.json and what it names.
    const auto manifestText = vfs.readText("game.json");
    std::optional<GameManifest> manifest;
    if (!manifestText) {
        error("game.json", 0, "missing");
    } else {
        ++report.files;
        std::string why;
        manifest = parseManifest(*manifestText, &why);
        if (!manifest) error("game.json", 0, why);
    }
    if (manifest) {
        const auto named = [&](const std::string& key, const std::string& path) {
            if (!path.empty() && !vfs.exists(path)) {
                error("game.json", lineOf(*manifestText, "\"" + key + "\""),
                      std::format("{} {} does not exist", key, path));
            }
        };
        named("startMap", manifest->startMap);
        named("player", manifest->player);
        named("environment", manifest->environment);
        named("startScript", manifest->startScript);
    }

    // Maps: they parse, the start spawn exists, entity classes have prefabs.
    const std::string prefabFolder = manifest ? manifest->prefabs : "prefabs";
    for (const std::string& file : walkProject(project, ".tmj")) {
        ++report.files;
        const auto text = vfs.readText(file);
        const auto map = text ? world::parseTiledMap(*text, file,
                                                     [&](std::string_view rel) {
                                                         const auto p =
                                                             assets::resolveRelative(file, rel);
                                                         return p ? vfs.read(*p) : std::nullopt;
                                                     })
                              : std::nullopt;
        if (!map) {
            error(file, 0, "the map does not parse (see the log)");
            continue;
        }
        if (manifest && file == manifest->startMap && !manifest->startSpawn.empty()) {
            const bool found = std::any_of(map->objects.begin(), map->objects.end(), [&](auto& o) {
                return o.cls == "Spawn" && o.name == manifest->startSpawn;
            });
            if (!found) {
                error("game.json", lineOf(*manifestText, "\"startSpawn\""),
                      std::format("{} has no Spawn named {}", file, manifest->startSpawn));
            }
        }
        std::set<std::string> reported;
        for (const world::MapObject* o : map->objectsIn("Entities")) {
            if (o->cls.empty() || o->cls == "Spawn" || o->cls == "Warp" || o->cls == "Spawner") {
                continue;
            }
            const std::string prefab = prefabFolder + "/" + o->cls + ".json";
            if (!vfs.exists(prefab) && reported.insert(o->cls).second) {
                error(file, lineOf(*text, "\"" + o->cls + "\""),
                      std::format("object {} has class {}, but {} does not exist", o->name, o->cls,
                                  prefab));
            }
        }
    }

    // Prefabs: they parse, and the files they name exist.
    for (const std::string& file : walkProject(project, ".json")) {
        if (!file.starts_with(prefabFolder + "/")) continue;
        ++report.files;
        const auto text = vfs.readText(file);
        std::string why;
        const auto prefab = text ? scene::parsePrefab(*text, file, &why) : std::nullopt;
        if (!prefab) {
            error(file, 0, why.empty() ? "cannot be read" : why);
            continue;
        }
        for (const scene::PrefabComponent& c : prefab->components) {
            for (const scene::PrefabField& f : c.fields) {
                if (f.value.kind != scene::FieldValue::Kind::Text || f.value.text.empty() ||
                    !isAssetPath(f.value.text)) {
                    continue;
                }
                const auto relative = assets::resolveRelative(file, f.value.text);
                const bool found = vfs.exists(f.value.text) || (relative && vfs.exists(*relative));
                if (!found) {
                    error(file, lineOf(*text, f.value.text),
                          std::format("{}.{} names {}, which does not exist", c.type, f.name,
                                      f.value.text));
                }
            }
        }
    }

    // Scripts compile.
    for (const std::string& file : walkProject(project, ".lua")) {
        ++report.files;
#if OBSKUR_SCRIPTING
        const auto text = vfs.readText(file);
        if (!text) continue;
        lua_State* L = luaL_newstate();
        const std::string chunk = "@" + file;
        if (luaL_loadbufferx(L, text->data(), text->size(), chunk.c_str(), "t") != LUA_OK) {
            report.errors.push_back(lua_tostring(L, -1)); // "file:line: message"
        }
        lua_close(L);
#endif
    }

    // Records: generic structure, and the registered types in full.
    std::map<std::string, std::map<std::string, std::pair<std::string, std::string>>> ids;
    for (const std::string& file : walkProject(project, ".json")) {
        if (!file.starts_with("data/")) continue;
        const std::string folder = file.substr(0, file.find_last_of('/'));
        ++report.files;
        const auto text = vfs.readText(file);
        const auto doc = nlohmann::json::parse(text.value_or(""), nullptr, false);
        if (!doc.is_object()) {
            error(file, 0, "not a JSON object of records");
            continue;
        }
        for (const auto& [id, fields] : doc.items()) {
            const int line = lineOf(*text, "\"" + id + "\"");
            if (!fields.is_object()) {
                error(file, line, std::format("{}: a record is a JSON object", id));
                continue;
            }
            std::string base;
            if (const auto b = fields.find("base"); b != fields.end() && b->is_string()) {
                base = b->get<std::string>();
            }
            auto& known = ids[folder];
            if (const auto it = known.find(id); it != known.end()) {
                error(file, line,
                      std::format("{}: duplicate id (first in {})", id, it->second.first));
                continue;
            }
            known.emplace(id, std::pair{where(file, line), base});
        }
    }
    for (const auto& [folder, known] : ids) {
        for (const auto& [id, origin] : known) {
            std::set<std::string> chain{id};
            for (std::string base = origin.second; !base.empty();) {
                const auto it = known.find(base);
                if (it == known.end()) {
                    report.errors.push_back(std::format("{}: {}: base {} does not exist in {}",
                                                        origin.first, id, base, folder));
                    break;
                }
                if (!chain.insert(base).second) {
                    report.errors.push_back(
                        std::format("{}: {}: base chain loops through {}", origin.first, id, base));
                    break;
                }
                base = it->second.second;
            }
        }
    }
    if (records != nullptr) {
        records->logIssues = false; // reported below, with the rest
        for (const data::Issue& i : records->load(vfs)) {
            // Missing and looping bases are reported above for every folder, typed or not.
            if (i.message.find(": base ") != std::string::npos) continue;
            report.errors.push_back(i.text());
        }
    }

    // String tables and the keys the project uses.
    data::Strings strings;
    std::vector<fs::path> tables;
    for (const std::string& file : walk(vfs, "strings", ".csv")) {
        if (const auto real = vfs.resolve(file)) tables.push_back(*real);
    }
    std::vector<std::string> scan;
    for (const char* folder : {"scripts", "data", "prefabs", "maps", "dialogue"}) {
        if (fs::is_directory(project / folder)) {
            scan.push_back((project / folder).generic_string());
        }
    }
    if (!tables.empty()) {
        const StringsReport s = checkStrings(strings, tables, scan);
        for (const std::string& i : s.issues) report.errors.push_back(i);
        const std::string root = project.generic_string() + "/";
        for (const auto& [key, refs] : s.missing) {
            for (const std::string& ref : refs) {
                const std::string_view at =
                    ref.starts_with(root) ? std::string_view(ref).substr(root.size()) : ref;
                report.errors.push_back(std::format("{}: missing string key {}", at, key));
            }
        }
        for (const auto& [locale, keys] : s.untranslated) {
            for (const std::string& key : keys) {
                report.warnings.push_back(
                    std::format("strings: {} has no text for {}", locale, key));
            }
        }
        report.files += static_cast<int>(tables.size());
    }
    return report;
}

bool newProject(const fs::path& templateDir, const fs::path& dest, const std::string& title,
                std::string* error) {
    const auto fail = [error](std::string why) {
        if (error != nullptr) *error = std::move(why);
        return false;
    };
    std::error_code ec;
    if (!fs::is_regular_file(templateDir / "game.json", ec)) {
        return fail(std::format("{} is not a project template (no game.json)",
                                templateDir.generic_string()));
    }
    if (fs::exists(dest, ec) && !fs::is_empty(dest, ec)) {
        return fail(std::format("{} exists and is not empty", dest.generic_string()));
    }
    fs::create_directories(dest, ec);
    fs::copy(templateDir, dest, fs::copy_options::recursive | fs::copy_options::overwrite_existing,
             ec);
    if (ec) return fail(std::format("cannot copy the template: {}", ec.message()));
    if (!title.empty()) {
        const fs::path manifest = dest / "game.json";
        std::ifstream in(manifest, std::ios::binary);
        nlohmann::ordered_json j = nlohmann::ordered_json::parse(
            std::string(std::istreambuf_iterator<char>(in), {}), nullptr, false);
        in.close();
        if (!j.is_object()) return fail("the template's game.json is not a JSON object");
        j["title"] = title;
        std::ofstream out(manifest, std::ios::binary | std::ios::trunc);
        out << j.dump(2) << "\n";
        if (!out) return fail("cannot write game.json");
    }
    return true;
}

} // namespace obskur::cook
