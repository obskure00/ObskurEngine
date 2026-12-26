#include "tools/cook/validate_project.hpp"
#include "rpg/dialogue/ink.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/project_runtime.hpp"
#include "rpg/quests/quests.hpp"
#include "rpg/shops/shops.hpp"
#include "rpg/state/regions.hpp"
#include <sstream>

#include "sim/anim/saddle.hpp"
#include "sim/assets/sound.hpp"
#include "sim/assets/vfs.hpp"
#include "sim/data/game_manifest.hpp"
#include "sim/data/strings.hpp"
#include "sim/scene/prefab.hpp"
#include "sim/scene/reflect.hpp"
#include "sim/world/tiled_map.hpp"
#include "tools/cook/strings_cook.hpp"

#if OBSKUR_SCRIPTING
extern "C" {
#include <lauxlib.h>
#include <lua.h>
}
#endif

#include <nlohmann/json.hpp>

#include "core/local_file.hpp"
#include "rpg/save/save.hpp"
#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <set>

namespace obskur::cook {
namespace {

namespace fs = std::filesystem;

constexpr std::array<std::string_view, 6> kAssetExtensions = {".png", ".json", ".lua",
                                                              ".tmj", ".tsj",  ".fnt"};

bool isAssetPath(std::string_view text) {
    return assets::isSoundPath(text) ||
           std::any_of(kAssetExtensions.begin(), kAssetExtensions.end(),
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

    // Build the graph before resolving cross-map references (the target may sort later).
    rpg::RouteGraph routes;
    std::vector<std::pair<std::string, std::string>> enemies, encounters, npcs;
    struct Reference {
        std::string file, folder, id;
    };
    std::vector<Reference> recordRefs;
    auto reference = [&](const std::string& file, const std::string& field,
                         const std::string& value) {
        if (value.empty()) return;
        if (manifest && manifest->systems.actors) {
            if (field == "PartyMember.brain" || field == "Brain.def")
                recordRefs.push_back({file, "brains", value});
            if (field == "Faction.id") recordRefs.push_back({file, "factions", value});
        }
        if (field == "Npc.def") npcs.emplace_back(file, value);
        if (field == "Enemy.def" || field == "Spawner.enemy") enemies.emplace_back(file, value);
        if (field == "Spawner.encounter") encounters.emplace_back(file, value);
        if (field == "Pickup.item") recordRefs.push_back({file, "items", value});
        if (field == "Chest.loot") recordRefs.push_back({file, "loot", value});
        if (field == "Chest.items") {
            std::vector<rpg::ItemStack> items;
            std::string why;
            if (!rpg::parseStacks(value, items, &why)) error(file, 0, why);
            for (auto& stack : items) recordRefs.push_back({file, "items", stack.item});
        }
    };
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
        routes.index(*map);
        if (manifest && file == manifest->startMap && !manifest->startSpawn.empty() &&
            !routes.hasSpawn(file, manifest->startSpawn))
            error("game.json", lineOf(*manifestText, "\"startSpawn\""),
                  std::format("{} has no Spawn named {}", file, manifest->startSpawn));
        std::set<std::string> reported;
        for (const world::MapObject* o : map->objectsIn("Entities")) {
            auto prop = [&](const char* key) { return world::propertyText(o->properties, key); };
            if (o->cls == "Spawner") {
                auto enemy = prop("Spawner.enemy"), encounter = prop("Spawner.encounter");
                if (enemy.empty() && encounter.empty())
                    error(file, 0, "Spawner needs an enemy or encounter");
                if (!enemy.empty()) enemies.emplace_back(file, enemy);
                if (!encounter.empty()) encounters.emplace_back(file, encounter);
            }
            for (auto field : {"Npc.def", "Enemy.def", "Pickup.item", "Chest.loot", "Chest.items",
                               "PartyMember.brain", "Brain.def", "Faction.id"})
                reference(file, field, prop(field));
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

    const auto seen = manifest ? routes.reachable(manifest->startMap) : std::set<std::string>{};
    for (const auto& [file, region] : routes.regions()) {
        for (const auto& warp : region.exits) {
            if (!routes.regions().contains(warp.target))
                error(file, 0, "unknown warp map " + warp.target);
            else if (!warp.spawn.empty() && !routes.hasSpawn(warp.target, warp.spawn))
                error(file, 0, "missing spawn " + warp.spawn + " in " + warp.target);
        }
        if (!manifest) continue;
        if (!seen.contains(file))
            report.warnings.push_back("map has no warp path from start: " + file);
        else
            report.reachable.push_back("map " + file);
    }
    struct Loadout {
        std::string file, known, bindings;
    };
    std::vector<Loadout> loadouts;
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
        if (auto whyMount = anim::mountProblem(*prefab); !whyMount.empty())
            error(file, 0, whyMount);
        for (const scene::PrefabComponent& c : prefab->components) {
            if (manifest && manifest->systems.combat && c.type == "Abilities") {
                Loadout slots{file, {}, {}};
                for (const auto& field : c.fields) {
                    if (field.name == "known") slots.known = field.value.text;
                    if (field.name == "bindings") slots.bindings = field.value.text;
                }
                loadouts.push_back(std::move(slots));
            }
            const auto type = scene::findComponent(c.type);
            for (const scene::PrefabField& f : c.fields) {
                if (f.value.kind != scene::FieldValue::Kind::Text) continue;
                const auto& value = f.value.text;
                reference(file, c.type + "." + f.name, value);
                if (value.empty()) continue;
                // Scripts are read directly from the VFS. Reflected asset IDs
                // are loaded relative to the component's defining prefab.
                const bool script = c.type == "Script" && f.name == "path";
                const bool asset = scene::isAssetField(type, f.name);
                if (!script && !asset && !isAssetPath(value)) continue;
                // Preserve both interpretations for game-specific text fields.
                const auto relative = assets::resolveRelative(c.base, value);
                const bool found =
                    (!asset && vfs.exists(value)) || (!script && relative && vfs.exists(*relative));
                if (!found) {
                    const char* base = script  ? "the virtual root"
                                       : asset ? "the prefab"
                                               : "the virtual root or the prefab";
                    error(file, lineOf(*text, value),
                          std::format("{}.{} names {}, which does not exist relative to {}", c.type,
                                      f.name, value, base));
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
        std::string reason;
        if (manifest) {
            auto runtime = rpg::ProjectRuntime::build(manifest->systems, *records, reason);
            if (!runtime) {
                error("game.json", 0, reason);
            } else if (runtime->abilities) {
                if (runtime->enemies) {
                    for (const auto& id : records->ids<rpg::EnemyDef>()) {
                        const auto& file = runtime->enemies->enemy(id)->def.prefab;
                        if (!file.empty() && !vfs.exists(file))
                            error("enemies." + id, 0, "missing prefab " + file);
                    }
                }
                for (const auto& slots : loadouts)
                    if (auto why = runtime->checkBindings(slots.known, slots.bindings))
                        error(slots.file, 0, *why);
                for (const auto& id : records->ids<rpg::ProjectileDef>()) {
                    const auto& file = runtime->abilities->projectile(id)->prefab;
                    if (!file.empty() && !vfs.exists(file))
                        error("projectiles." + id, 0, "missing prefab " + file);
                }
            }
        }
    }

    auto check = [&](std::string file, std::string folder, const std::string& id) {
        if (!id.empty() && !ids["data/" + folder].contains(id))
            error(file, 0, "unknown " + folder + " id " + id);
    };
    for (auto& ref : recordRefs) check(ref.file, ref.folder, ref.id);
    for (auto& [file, id] : enemies) check(file, "enemies", id);
    for (auto& [file, id] : encounters) check(file, "encounters", id);
    for (auto& [file, id] : npcs) check(file, "npcs", id);
    if (records) {
        using namespace rpg;
        std::set<std::string> stock{
            "set_flag",          "flag", "play_sfx",  "has_item",    "give_item",
            "take_item",         "gold", "open_shop", "start_quest", "advance_quest",
            "complete_objective"};
        if (manifest && manifest->systems.crafting) {
            stock.insert("gather");
            stock.insert("craft");
        }
        if (manifest && manifest->systems.reputation) {
            stock.insert("standing");
            stock.insert("change_standing");
        }
        if (manifest) {
            for (const auto& name : manifest->inkExternals) {
                if (stock.contains(name) || name == "standing" || name == "change_standing" ||
                    name == "gather" || name == "craft")
                    error("game.json", lineOf(*manifestText, "\"inkExternals\""),
                          "reserved Ink external " + name);
                else
                    stock.insert(name);
            }
        }
        for (auto& id : records->ids<NpcDef>()) {
            auto* def = records->find<NpcDef>(id);
            auto file = ids["data/npcs"][id].first;
            check(file, "shops", def->shop);
            if (!def->travelPrefab.empty()) {
                auto text = vfs.readText(def->travelPrefab);
                auto prefab = text ? scene::parsePrefab(*text, def->travelPrefab) : std::nullopt;
                if (!prefab || !validTravelPrefab(*prefab))
                    error(file, 0, "invalid travel prefab " + def->travelPrefab);
                const auto plan = itinerary(def->schedule);
                if (!plan) {
                    error(file, 0, "invalid regional schedule for " + id);
                } else {
                    std::set<std::pair<std::string, std::string>> checked;
                    for (const auto& stop : *plan)
                        if (checked.emplace(stop.map, stop.spawn).second &&
                            !routes.hasSpawn(stop.map, stop.spawn))
                            error(file, 0, "unknown stop " + stop.map + "#" + stop.spawn);
                }
            }
            for (auto& path : {def->portrait, def->blip})
                if (!path.empty() && !vfs.exists(path)) error(file, 0, "missing asset " + path);
            if (def->story.empty()) continue;
            auto bytes = vfs.readText(def->story);
            auto story = bytes ? InkStory::fromJson(*bytes) : nullptr;
            if (!story) {
                error(file, 0, "missing or invalid story " + def->story);
                continue;
            }
            for (auto& fn : story->externals())
                if (!stock.contains(fn)) error(def->story, 0, "unknown Ink external " + fn);
            if (!def->knot.empty() && !InkRunner(story).jump(def->knot))
                error(file, 0, "unknown Ink knot " + def->knot);
        }
        for (auto& id : records->ids<ShopDef>()) {
            auto* def = records->find<ShopDef>(id);
            auto file = ids["data/shops"][id].first;
            check(file, "items", def->currency);
            auto lines = parseStock(def->stock);
            if (!lines)
                error(file, 0, "invalid stock for " + id);
            else
                for (auto& line : *lines) check(file, "items", line.item);
        }
        for (auto& id : records->ids<ItemDef>()) {
            auto& icon = records->find<ItemDef>(id)->icon;
            if (!icon.empty() && !vfs.exists(icon)) error(id, 0, "missing asset " + icon);
        }
        auto rewards = [&](const std::string& file, const std::string& list) {
            std::vector<std::string> problems;
            for (auto& r : parseRewards(list, &problems))
                if (r.kind == Reward::Kind::Item) check(file, "items", r.target);
            for (auto& problem : problems) error(file, 0, problem);
        };
        std::string sources;
        for (auto ext : {".lua", ".ink"})
            for (auto& file : walkProject(project, ext))
                sources += vfs.readText(file).value_or("") + "\n";
        for (auto& id : records->ids<QuestDef>()) {
            auto* q = records->find<QuestDef>(id);
            std::istringstream stages(q->stages);
            std::string file = ids["data/quests"][id].first;
            for (std::string name; std::getline(stages, name, ',');) {
                name.erase(0, name.find_first_not_of(" \t"));
                name.erase(name.find_last_not_of(" \t") + 1);
                check(file, "quest_stages", id + "." + name);
            }
            rewards(file, q->rewards);
            if (sources.find("start_quest(\"" + id + "\"") != std::string::npos ||
                sources.find("quests.start(\"" + id + "\"") != std::string::npos)
                report.reachable.push_back("quest start referenced " + id);
            else
                report.warnings.push_back("no literal quest start found for " + id);
        }
        for (auto& id : records->ids<QuestStageDef>()) {
            auto* stage = records->find<QuestStageDef>(id);
            auto file = ids["data/quest_stages"][id].first;
            std::vector<std::string> problems;
            for (auto& obj : parseObjectives(stage->objectives, &problems)) {
                if (obj.kind == ObjectiveKind::Collect) check(file, "items", obj.target);
                if (obj.kind == ObjectiveKind::Talk) check(file, "npcs", obj.target);
                if (obj.kind == ObjectiveKind::Defeat && obj.target != "any")
                    check(file, "enemies", obj.target);
            }
            for (auto& why : problems) error(file, 0, why);
            rewards(file, stage->rewards);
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
    const auto templateRoot = fs::canonical(templateDir, ec);
    if (ec) return fail("cannot resolve the template");
    const auto source = readLocalText(templateRoot / "game.json");
    if (!source) return fail("cannot read the template's game.json");
    auto manifest = nlohmann::ordered_json::parse(*source, nullptr, false);
    if (!manifest.is_object()) return fail("the template's game.json is not a JSON object");
    std::string titled;
    if (!title.empty()) {
        if (fs::exists(templateRoot / "game.json.tmp", ec) || ec)
            return fail("the template must leave game.json.tmp free for retitling");
        manifest["title"] = title;
        try {
            titled = manifest.dump(2) + "\n";
        } catch (const nlohmann::json::exception&) {
            return fail("cannot encode the project title");
        }
    }

    // Never create a destination that a recursive template copy will visit.
    const auto absolute = fs::absolute(dest, ec);
    if (ec) return fail("cannot resolve destination");
    auto target = fs::weakly_canonical(absolute, ec);
    if (ec) return fail("cannot resolve destination");
    if (!target.has_filename()) target = target.parent_path();
    for (auto path = target; !path.empty(); path = path.parent_path()) {
        const bool exists = fs::exists(path, ec);
        if (ec) return fail("cannot inspect destination");
        if (exists && fs::equivalent(path, templateRoot, ec))
            return fail("destination is inside the template");
        if (ec) return fail("cannot compare destination with template");
        if (path == path.root_path()) break;
    }
    const bool existing = fs::exists(target, ec);
    if (ec) return fail("cannot inspect destination");
    if (existing && (!fs::is_directory(target, ec) || !fs::is_empty(target, ec) || ec))
        return fail(std::format("{} exists and is not empty", dest.generic_string()));

    // Copy to a new sibling for a new project. A pre-existing empty directory
    // must keep its identity (e.g. the user's current working directory).
    auto output = target;
    if (!existing) {
        output += ".obskur-new";
        if (!fs::create_directories(output, ec))
            return fail("cannot create project staging directory " + output.generic_string());
    }
    const auto abandon = [&](const std::string& why) {
        if (!existing) {
            std::error_code ignored;
            fs::remove_all(output, ignored);
        }
        return fail(why);
    };
    fs::copy(templateRoot, output, fs::copy_options::recursive | fs::copy_options::copy_symlinks,
             ec);
    if (ec) return abandon("cannot copy the template: " + ec.message());
    if (!titled.empty() && !rpg::writeAtomic(output / "game.json", titled))
        return abandon("cannot write game.json");
    if (!existing) {
        fs::rename(output, target, ec);
        if (ec) return abandon("cannot publish the new project: " + ec.message());
    }
    return true;
}

} // namespace obskur::cook
