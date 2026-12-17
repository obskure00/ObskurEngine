#include "rpg/records.hpp"
#include "sim/data/records.hpp"
#include "sim/scene/scene.hpp"
#include "tools/cook/validate_project.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>

namespace {

namespace fs = std::filesystem;

fs::path freshProject(const char* name) {
    const fs::path dir = fs::temp_directory_path() / "obskur_tests" / name;
    fs::remove_all(dir);
    std::string error;
    REQUIRE_MESSAGE(obskur::cook::newProject(OBSKUR_PROJECT_TEMPLATE, dir, "Test game", &error),
                    error);
    return dir;
}

void replaceIn(const fs::path& file, const std::string& from, const std::string& to) {
    std::ifstream in(file, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), {});
    in.close();
    const std::size_t at = text.find(from);
    REQUIRE_MESSAGE(at != std::string::npos, from);
    text.replace(at, from.size(), to);
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
}

bool hasError(const obskur::cook::ProjectReport& r, const std::string& part) {
    return std::any_of(r.errors.begin(), r.errors.end(),
                       [&](const std::string& e) { return e.find(part) != std::string::npos; });
}

} // namespace

TEST_CASE("a project made from the template validates") {
    obskur::scene::registerEngineTypes();
    const fs::path dir = freshProject("validate_template");
    std::ifstream manifest(dir / "game.json");
    const std::string text((std::istreambuf_iterator<char>(manifest)), {});
    CHECK(text.find("\"title\": \"Test game\"") != std::string::npos);
    CHECK(fs::exists(dir / ".github" / "workflows" / "ci.yml"));

    obskur::data::Records records;
    obskur::rpg::registerRecords(records); // as obskur_cook validate does
    const auto report = obskur::cook::validateProject(dir, OBSKUR_ENGINE_ASSETS, &records);
    CHECK_MESSAGE(report.ok(), (report.errors.empty() ? std::string() : report.errors.front()));
    CHECK(report.files >= 8);

    std::string error;
    CHECK_FALSE(obskur::cook::newProject(OBSKUR_PROJECT_TEMPLATE, dir, "Again", &error));
    CHECK(error.find("not empty") != std::string::npos);
}

TEST_CASE("validation finds broken references with their place") {
    obskur::scene::registerEngineTypes();
    const fs::path dir = freshProject("validate_broken");
    replaceIn(dir / "data" / "items" / "items.json", "\"base\": \"potion\"",
              "\"base\": \"potoin\"");
    replaceIn(dir / "prefabs" / "Player.json", "../sprites/player.png", "../sprites/hero.png");
    replaceIn(dir / "scripts" / "start.lua", "@intro.hello", "@intro.helo");
    replaceIn(dir / "scripts" / "beacon.lua", "t = t + dt", "t = t +");
    replaceIn(dir / "game.json", "\"startSpawn\": \"start\"", "\"startSpawn\": \"begin\"");
    replaceIn(dir / "data" / "items" / "items.json", "\"value\": 20", "\"price\": 20");
    fs::remove(dir / "prefabs" / "Beacon.json");

    obskur::data::Records records;
    obskur::rpg::registerRecords(records);
    const auto r = obskur::cook::validateProject(dir, OBSKUR_ENGINE_ASSETS, &records);
    CHECK_FALSE(r.ok());
    CHECK(hasError(r, "data/items/items.json:7: hi_potion: base potoin does not exist"));
    CHECK(hasError(
        r,
        "data/items/items.json:5: potion: ItemDef has no field price")); // typed by the RPG records
    CHECK(hasError(r, "prefabs/Player.json:4: Sprite.image names ../sprites/hero.png"));
    CHECK(hasError(r, "scripts/start.lua:4: missing string key intro.helo"));
    CHECK(hasError(r, "scripts/beacon.lua:5:"));
    CHECK(hasError(r, "maps/start.tmj has no Spawn named begin"));
    CHECK(hasError(r, "has class Beacon, but prefabs/Beacon.json does not exist"));
    CHECK(r.errors.size() == 7);
}

TEST_CASE("sample validation diagnoses RPG references at their source") {
    obskur::scene::registerEngineTypes();
    const auto dir = fs::temp_directory_path() / "obskur_tests" / "broken_sample";
    fs::remove_all(dir);
    fs::copy(fs::path(OBSKUR_SOURCE_DIR) / "games/sample", dir, fs::copy_options::recursive);
    const auto town = dir / "maps/town.tmj";
    replaceIn(town, "crypt.tmj", "absent.tmj");
    replaceIn(town, "\"type\": \"SavePoint\"",
              "\"type\": \"Spawner\", \"properties\": "
              "[{\"name\":\"Spawner.enemy\",\"type\":\"string\",\"value\":\"bogus\"}]");
    replaceIn(dir / "maps/crypt.tmj", "\"value\": \"start\"", "\"value\": \"nowhere\"");
    replaceIn(dir / "data/npcs/records.json", "\"knot\": \"mira\"",
              "\"knot\": \"absent\", \"portrait\": \"missing.png\"");
    replaceIn(dir / "crypt.ink.json", "start_quest", "unknown_action");
    replaceIn(dir / "data/quests/records.json", "bell 1", "absent 1");
    replaceIn(dir / "data/quest_stages/records.json", "talk mira", "talk nobody");
    obskur::data::Records records;
    obskur::rpg::registerRecords(records);
    auto report = obskur::cook::validateProject(dir, OBSKUR_ENGINE_ASSETS, &records);
    for (auto msg :
         {"unknown warp map", "missing spawn nowhere", "unknown enemies id bogus",
          "unknown Ink knot absent", "unknown Ink external unknown_action",
          "missing asset missing.png", "unknown items id absent", "unknown npcs id nobody"})
        CHECK_MESSAGE(hasError(report, msg), msg);
}

TEST_CASE("cook checks project system records before starting the game") {
    obskur::scene::registerEngineTypes();
    const auto root = freshProject("project_systems");
    auto validate = [&] {
        obskur::data::Records records;
        obskur::rpg::registerRecords(records);
        return obskur::cook::validateProject(root, OBSKUR_ENGINE_ASSETS, &records);
    };
    replaceIn(root / "game.json", "{", R"({"systems":{"stats":true,"statuses":true},)");
    CHECK(hasError(validate(), "systems.stats: requires at least one stat"));
    fs::create_directories(root / "data/stats");
    fs::create_directories(root / "data/statuses");
    auto stats = root / "data/stats/base.json";
    std::ofstream(stats) << R"({"hp":{"formula":"missing + 1"}})";
    CHECK(hasError(validate(), "systems.stats: hp"));
    std::ofstream(stats) << R"({"hp":{"value":10,"resource":true}})";
    auto effects = root / "data/statuses/poison.json";
    std::ofstream(effects) << R"({"poison":{"tickStat":"missing","tickAmount":-1}})";
    CHECK(hasError(validate(), "systems.statuses: poison: ticks missing"));
    replaceIn(effects, "missing", "hp");
    CHECK(validate().ok());
}

TEST_CASE("combat projects validate dependency records, costs, rules and authored action slots") {
    obskur::scene::registerEngineTypes();
    const auto root = freshProject("combat_setup");
    auto validate = [&] {
        obskur::data::Records records;
        obskur::rpg::registerRecords(records);
        return obskur::cook::validateProject(root, OBSKUR_ENGINE_ASSETS, &records);
    };
    replaceIn(root / "game.json", "{", R"({"systems":{"stats":true,"combat":true},)");
    auto write = [&](const char* folder, const char* text) {
        auto dir = root / "data" / folder;
        fs::create_directories(dir);
        std::ofstream(dir / "defs.json") << text;
    };
    write("stats", R"({"hp":{"value":15,"resource":true},"attack":{"value":4}})");
    CHECK(hasError(validate(), "requires data/factions"));
    write("factions", R"({"hero":{"allies":"missing"}})");
    CHECK(hasError(validate(), "missing is not a faction"));
    write("factions", R"({"hero":{},"enemy":{}})");
    CHECK(hasError(validate(), "requires data/abilities"));
    write("abilities", R"({"strike":{"effects":"area","cost":"attack 1"}})");
    CHECK(hasError(validate(), "attack is not a resource"));
    write("abilities", R"({"strike":{"effects":"projectile","projectile":"bolt"}})");
    CHECK(hasError(validate(), "bolt is not a projectile"));
    write("projectiles", R"({"bolt":{"onHit":"freeze"}})");
    CHECK(hasError(validate(), "requires systems.statuses"));
    replaceIn(root / "game.json", R"("combat":true)", R"("combat":true,"statuses":true)");
    CHECK(hasError(validate(), "unknown status freeze"));
    write("statuses", R"({"freeze":{"duration":1}})");
    write("projectiles", R"({"bolt":{"prefab":"prefabs/Missing.json"}})");
    CHECK(hasError(validate(), "missing prefab prefabs/Missing.json"));
    write("projectiles", R"({"bolt":{"onHit":"freeze"}})");
    write("combat", R"({"rules":{"formula":"invalid_field + 1"}})");
    CHECK(hasError(validate(), "combat.rules"));
    write("combat", R"({"rules":{"healthStat":"attack"}})");
    CHECK(hasError(validate(), "healthStat requires a resource"));
    write("combat", R"({"rules":{}})");
    auto slots = root / "prefabs/Slots.json";
    std::ofstream(slots) << R"({"components":{"Abilities":{"known":"lost","bindings":"attack"}}})";
    CHECK(hasError(validate(), "unknown ability lost"));
    replaceIn(slots, "lost", "strike");
    CHECK(hasError(validate(), "missing ability for attack"));
    replaceIn(slots, "attack", "attack other");
    CHECK(hasError(validate(), "other is missing from Abilities.known"));
    replaceIn(slots, "other", "strike, attack strike");
    CHECK(hasError(validate(), "duplicate action attack"));
    replaceIn(slots, ", attack strike", "");
    CHECK(validate().ok());
}

TEST_CASE("project actors validate encounters, brain actions, bosses and companion records") {
    obskur::scene::registerEngineTypes();
    const auto root = freshProject("actors_setup");
    auto validate = [&] {
        obskur::data::Records records;
        obskur::rpg::registerRecords(records);
        return obskur::cook::validateProject(root, OBSKUR_ENGINE_ASSETS, &records);
    };
    replaceIn(root / "game.json", "{", R"({"systems":{"stats":true,"combat":true,"actors":true},)");
    auto write = [&](const char* folder, const char* text) {
        auto dir = root / "data" / folder;
        fs::create_directories(dir);
        std::ofstream(dir / "defs.json") << text;
    };
    write("stats", R"({"hp":{"value":15,"resource":true}})");
    write("factions", R"({"hero":{},"monsters":{}})");
    write("abilities", R"({"bite":{"effects":"area"}})");
    write("brains", R"({"guard":{"abilities":"missing 1"}})");
    CHECK(hasError(validate(), "unknown ability missing"));
    write("brains", R"({"guard":{"abilities":"bite 1"}})");
    write("enemies", R"({"warden":{"brain":"lost"}})");
    CHECK(hasError(validate(), "unknown brain lost"));
    write("enemies", R"({"warden":{"faction":"absent"}})");
    CHECK(hasError(validate(), "unknown faction absent"));
    write("enemies", R"({"warden":{"stats":"missing 42"}})");
    CHECK(hasError(validate(), "unknown stat missing"));
    write("enemies", R"({"warden":{"loot":"absent"}})");
    CHECK(hasError(validate(), "unknown loot absent"));
    write("enemies", R"({"warden":{"healthStat":"life"}})");
    CHECK(hasError(validate(), "healthStat must match"));
    write("enemies", R"({"warden":{"brain":"guard","boss":true,"phases":"0.5 rage"}})");
    CHECK(hasError(validate(), "unknown phase brain rage"));
    write("brains", R"({"guard":{},"rage":{"abilities":"bite 1"}})");
    write("encounters", R"({"watch":{"enemies":"unknown 1"}})");
    CHECK_FALSE(validate().ok());
    write("encounters", R"({"watch":{"enemies":"warden 1"}})");
    std::ofstream(root / "prefabs/Mate.json")
        << R"({"components":{"PartyMember":{"brain":"lost"}}})";
    CHECK(hasError(validate(), "unknown brains id lost"));
    replaceIn(root / "prefabs/Mate.json", "lost", "guard");
    CHECK(validate().ok());
    write("enemies", R"({"warden":{"prefab":"prefabs/No.json"}})");
    CHECK(hasError(validate(), "missing prefab prefabs/No.json"));
}
