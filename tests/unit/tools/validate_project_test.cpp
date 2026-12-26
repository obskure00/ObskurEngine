#include "rpg/records.hpp"
#include "sim/data/records.hpp"
#include "sim/scene/scene.hpp"
#include "support/module_project.hpp"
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

TEST_CASE("cook accepts only declared native Ink extensions and protects stock functions") {
    obskur::scene::registerEngineTypes();
    const auto dir = fs::temp_directory_path() / "obskur_tests" / "module_ink";
    fs::remove_all(dir);
    fs::create_directories(dir);
    fs::copy(fs::path(OBSKUR_SOURCE_DIR) / "games/sample", dir, fs::copy_options::recursive);
    replaceIn(dir / "crypt.ink.json", "start_quest", "module_action");
    auto validate = [&] {
        obskur::data::Records records;
        obskur::rpg::registerRecords(records);
        return obskur::cook::validateProject(dir, OBSKUR_ENGINE_ASSETS, &records);
    };
    CHECK(hasError(validate(), "unknown Ink external module_action"));
    const auto manifest = dir / "game.json";
    replaceIn(manifest, "{", R"({"inkExternals":["module_action"],)");
    const auto report = validate();
    CHECK_MESSAGE(report.ok(), (report.errors.empty() ? std::string() : report.errors.front()));
    replaceIn(manifest, "module_action", "module_actions");
    CHECK(hasError(validate(), "unknown Ink external module_action"));
    replaceIn(manifest, "module_actions", "craft");
    CHECK(hasError(validate(), "reserved Ink external craft"));
    replaceIn(manifest, "craft", "flag");
    CHECK(hasError(validate(), "reserved Ink external flag"));
    for (auto list : {R"("flag")", R"([""])", R"(["has space"])", R"(["a","a"])", "[2]"}) {
        replaceIn(manifest, R"(["flag"])", list);
        CHECK(hasError(validate(), "inkExternals:"));
        replaceIn(manifest, list, R"(["flag"])");
    }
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

TEST_CASE("cook checks crafting ingredients, fixed quantities, harvest days and price flags") {
    obskur::scene::registerEngineTypes();
    const auto root = freshProject("crafting_setup");
    auto validate = [&] {
        obskur::data::Records records;
        obskur::rpg::registerRecords(records);
        return obskur::cook::validateProject(root, OBSKUR_ENGINE_ASSETS, &records);
    };
    replaceIn(root / "game.json", "{", R"({"systems":{"crafting":true},)");
    fs::rename(root / "data/items", root / "starter_items");
    CHECK(hasError(validate(), "systems.crafting: requires data/items"));
    fs::copy(fs::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/crafting", root,
             fs::copy_options::recursive);
    REQUIRE(validate().ok());
    auto stall = root / "data/shops/stall.json";
    replaceIn(stall, "marsh.market_day", "modules.reputation.met.guild");
    CHECK(hasError(validate(), "weaver.priceFlag requires systems.reputation"));
    replaceIn(stall, "modules.reputation.met.guild", "marsh.market_day");
    auto recipes = root / "data/recipes/weaving.json";
    for (const auto* row : {"", "reed,", "reed, reed", "reed x0", "reed x2-3", "reed L1",
                            "reed x1 x2", "absent", "reed x9999999999"}) {
        CAPTURE(row);
        std::ofstream(recipes) << R"({"weave":{"ingredients":")" << row
                               << R"(","output":"basket"}})";
        CHECK(hasError(validate(), "weave.ingredients"));
    }
    std::ofstream(recipes) << R"({"weave":{"ingredients":"reed","output":"absent"}})";
    CHECK(hasError(validate(), "weave.output: unknown item"));
    std::ofstream(recipes) << "{}";
    auto nodes = root / "data/gathering/banks.json";
    std::ofstream(nodes) << R"({"a":{"output":"lost"}})";
    CHECK(hasError(validate(), "a.output: unknown item"));
    for (const auto* count : {"-1", "0", "1.2", "3000000000"}) {
        std::ofstream(nodes) << R"({"a":{"output":"reed","days":)" << count << "}}";
        CHECK(hasError(validate(), "a.days: expected positive whole days"));
    }
    std::ofstream(nodes) << "{}";
    CHECK(hasError(validate(), "requires data/recipes or data/gathering"));
    replaceIn(root / "game.json", R"("crafting":true)", R"("crafting":false)");
    replaceIn(root / "data/shops/stall.json", "0.8", "0");
    auto disabled = validate();
    CHECK(hasError(disabled, "invalid price modifier for weaver"));
    CHECK(hasError(disabled, "unknown Ink external gather"));
    CHECK(hasError(disabled, "unknown Ink external craft"));
}

TEST_CASE("cook validates reputation without combat and reports missing Ink bindings") {
    obskur::scene::registerEngineTypes();
    const auto root = freshProject("reputation_setup");
    auto validate = [&] {
        obskur::data::Records records;
        obskur::rpg::registerRecords(records);
        return obskur::cook::validateProject(root, OBSKUR_ENGINE_ASSETS, &records);
    };
    replaceIn(root / "game.json", "{", R"({"systems":{"reputation":true},)");
    CHECK(hasError(validate(), "systems.reputation: requires data/factions"));
    for (const auto* folder : {"npcs", "standing_rules", "factions"})
        fs::create_directories(root / "data" / folder);
    std::ofstream(root / "data/factions/base.json") << R"({"guild":{}})";
    std::ofstream(root / "data/standing_rules/base.json")
        << R"({"endorsed":{"faction":"gone","minimum":10}})";
    CHECK(hasError(validate(), "endorsed: unknown faction gone"));
    replaceIn(root / "data/standing_rules/base.json", "gone", "guild");
    fs::copy_file(fs::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/reputation/dispute.ink.json",
                  root / "dispute.ink.json");
    std::ofstream(root / "data/npcs/base.json")
        << R"({"porter":{"story":"dispute.ink.json","knot":"report"}})";
    CHECK(validate().ok());
    replaceIn(root / "game.json", R"("reputation":true)", R"("reputation":false)");
    const auto disabled = validate();
    CHECK(hasError(disabled, "unknown Ink external standing"));
    CHECK(hasError(disabled, "unknown Ink external change_standing"));
}

TEST_CASE("cook checks optional skills only when enabled and diagnoses prerequisites") {
    obskur::scene::registerEngineTypes();
    const auto root = freshProject("skill_setup");
    auto validate = [&] {
        obskur::data::Records records;
        obskur::rpg::registerRecords(records);
        return obskur::cook::validateProject(root, OBSKUR_ENGINE_ASSETS, &records);
    };
    replaceIn(root / "game.json", "{", R"({"systems":{"stats":true,"skills":true},)");
    fs::create_directories(root / "data/stats");
    fs::create_directories(root / "data/skills");
    std::ofstream(root / "data/stats/base.json") << R"({"attack":{"value":4}})";
    CHECK(hasError(validate(), "systems.skills: requires at least one skill"));
    const auto path = root / "data/skills/tree.json";
    std::ofstream(path) << R"({"aim":{"stat":"attack","bonus":2,"prerequisites":"aim"}})";
    CHECK(hasError(validate(), "systems.skills: prerequisite cycle"));
    replaceIn(root / "game.json", R"("skills":true)", R"("skills":false)");
    CHECK(validate().ok());
    replaceIn(root / "game.json", R"("skills":false)", R"("skills":true)");
    std::ofstream(path) << R"({"aim":{"stat":"attack","bonus":2,"cost":1.5}})";
    CHECK(hasError(validate(), "systems.skills: aim: expected positive integer cost"));
    replaceIn(path, "1.5", "2");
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
    write("abilities", R"({"strike":{"effects":"parry","combo":"step","parryStagger":0.2}})");
    CHECK(hasError(validate(), "unknown combo ability step"));
    write("abilities", R"({"strike":{"effects":"parry","parryStagger":-1}})");
    CHECK(hasError(validate(), "parryStagger"));
    write("abilities", R"({"strike":{"effects":"parry","combo":"step","parryStagger":0.2},
                           "step":{"effects":"dodge","startup":0.1,"active":0.2,"recovery":0.3}})");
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

TEST_CASE("new projects validate the manifest and reject overlap before copying") {
    const auto root = fs::temp_directory_path() / "obskur_tests" / "template_retry";
    fs::remove_all(root);
    const auto source = root / "template";
    const auto dest = root / "game";
    fs::create_directories(source);
    std::string why;
    std::ofstream(source / "game.json") << "{";
    CHECK_FALSE(obskur::cook::newProject(source, dest, "Retry", &why));
    CHECK_FALSE(fs::exists(dest));
    CHECK_FALSE(obskur::cook::newProject(source, dest, "", &why));
    CHECK_FALSE(fs::exists(dest));
    std::ofstream(source / "game.json") << "{}";
    CHECK_FALSE(obskur::cook::newProject(source, source / "nested/game", "", &why));
    CHECK_FALSE(fs::exists(source / "nested"));
    const auto staging = root / "game.obskur-new";
    fs::create_directories(staging);
    std::ofstream(staging / "mine") << "keep";
    CHECK_FALSE(obskur::cook::newProject(source, dest, "Retry", &why));
    CHECK(fs::exists(staging / "mine"));
    fs::rename(staging, root / "mine");
    std::ofstream(source / "game.json.tmp") << "keep";
    CHECK_FALSE(obskur::cook::newProject(source, dest, "Retry", &why));
    CHECK_FALSE(fs::exists(dest));
    CHECK(fs::file_size(source / "game.json.tmp") == 4);
    fs::remove(source / "game.json.tmp");
    fs::create_directory(source / "game.json.tmp");
    CHECK_FALSE(obskur::cook::newProject(source, dest, "Retry", &why));
    CHECK_FALSE(fs::exists(dest));
    CHECK_FALSE(fs::exists(staging));
    fs::remove(source / "game.json.tmp");
    REQUIRE_MESSAGE(obskur::cook::newProject(source, dest / "", "Retry", &why), why);
    CHECK(fs::exists(dest / "game.json"));
    CHECK_FALSE(fs::exists(staging));
    const auto empty = root / "empty";
    fs::create_directory(empty);
    REQUIRE_MESSAGE(obskur::cook::newProject(source, empty, "", &why), why);
    CHECK(fs::file_size(empty / "game.json") == 2);
}

TEST_CASE("cook checks regional NPC prefabs, hours and destination spawns") {
    obskur::scene::registerEngineTypes();
    const auto root = freshProject("regional_stops");
    fs::create_directories(root / "data/npcs");
    auto validate = [&] {
        obskur::data::Records records;
        obskur::rpg::registerRecords(records);
        return obskur::cook::validateProject(root, OBSKUR_ENGINE_ASSETS, &records);
    };
    const auto file = root / "data/npcs/ferry.json";
    std::ofstream(file)
        << R"({"ferry":{"travelPrefab":"prefabs/Ferry.json","schedule":"0-24 maps/start.tmj#start work"}})";
    CHECK(hasError(validate(), "invalid travel prefab"));
    std::ofstream(root / "prefabs/Ferry.json") << R"({"components":{"Npc":{"def":"ferry"}}})";
    CHECK(validate().ok());
    replaceIn(file, "#start", "#unknown");
    CHECK(hasError(validate(), "unknown stop maps/start.tmj#unknown"));
    replaceIn(file, "0-24", "3-24");
    CHECK(hasError(validate(), "invalid regional schedule"));
}

TEST_CASE("cook: mount configuration needs directional controls, sheets and coherent parking") {
    obskur::scene::registerEngineTypes();
    const auto dir = freshProject("validate_mount");
    const auto file = dir / "prefabs" / "Rider.json";
    fs::create_directories(file.parent_path());
    std::ofstream(file)
        << R"({"components":{"Sprite":{},"Body":{},"Animator":{"sheet":"horse.json"},"Saddle":{"rider":"knight.json","action":"interact"},"PlayerControl":{"turnAnimator":false,"strideClip":"run"},"PersonalMount":{"id":"dawn","foot":"walk.json"}}})";
    obskur::data::Records records;
    obskur::rpg::registerRecords(records);
    auto validate = [&] {
        return obskur::cook::validateProject(dir, OBSKUR_ENGINE_ASSETS, &records);
    };
    CHECK(hasError(validate(), "directional PlayerControl"));
    replaceIn(file, "false", "true");
    CHECK(hasError(validate(), "walk.json"));
    replaceIn(file, "walk.json", "walk.png");
    CHECK(hasError(validate(), "PersonalMount needs id"));
    replaceIn(file, "walk.png", "walk.json");
    replaceIn(file, "\"dawn\"", "\"dawn\",\"parkedMap\":\"field.tmj\"");
    CHECK(hasError(validate(), "parking conflicts"));
    replaceIn(file, "\"interact\"", "\"interact\",\"mounted\":false");
    CHECK(hasError(validate(), "invalid parked"));
}

TEST_CASE("module compatibility: cook accepts Courtyard and a combined Millrace project") {
    using namespace obskur;
    scene::registerEngineTypes();
    const auto src = fs::path(OBSKUR_SOURCE_DIR);
    const auto root = fs::temp_directory_path() / "obskur_tests" / "module-project";
    fs::remove_all(root);
    test::stageModuleProject(src, root);
    const auto validate = [&](const fs::path& project) {
        data::Records records;
        rpg::registerRecords(records);
        return cook::validateProject(project, src / "assets", &records);
    };
    for (const auto& project : {src / "games/courtyard", root}) {
        const auto report = validate(project);
        CHECK_MESSAGE(report.ok(), (report.errors.empty() ? std::string() : report.errors.front()));
        CHECK(report.warnings.empty());
    }
    replaceIn(root / "game.json", R"("stats": true)", R"("stats": false)");
    CHECK(hasError(validate(root), "systems.skills requires systems.stats"));
}

TEST_CASE("Silent Chapel: cook checks the project and detects missing actor art") {
    using namespace obskur;
    scene::registerEngineTypes();
    const auto src = fs::path(OBSKUR_SOURCE_DIR);
    const auto root = fs::temp_directory_path() / "obskur_tests" / "chapel-validation";
    fs::remove_all(root);
    fs::create_directories(root);
    fs::copy(src / "games/chapel", root, fs::copy_options::recursive);
    const auto validate = [&] {
        data::Records records;
        rpg::registerRecords(records);
        return cook::validateProject(root, src / "assets", &records);
    };
    const auto report = validate();
    CHECK_MESSAGE(report.ok(), (report.errors.empty() ? std::string() : report.errors.front()));
    CHECK(report.warnings.empty());
    fs::copy(src / "art/chapel/painterly", root,
             fs::copy_options::recursive | fs::copy_options::overwrite_existing);
    auto painterly = validate();
    CHECK(painterly.ok());
    CHECK(painterly.warnings.empty());
    replaceIn(root / "data/shops/records.json", "ribbon x1", "lost_ribbon x1");
    CHECK(hasError(validate(), "lost_ribbon"));
    REQUIRE(fs::remove(root / "sprites/warden.png"));
    CHECK(hasError(validate(), "warden.png"));
}

TEST_CASE("validate: prefab assets and scripts use their runtime path bases") {
    obskur::scene::registerEngineTypes();
    const fs::path dir = freshProject("validate_runtime_paths");
    const auto validate = [&] { return obskur::cook::validateProject(dir, OBSKUR_ENGINE_ASSETS); };
    const auto player = dir / "prefabs/Player.json";
    REQUIRE(validate().ok());
    // Only the root has this image, but the loader starts at prefabs/.
    replaceIn(player, "../sprites/player.png", "sprites/player.png");
    CHECK(hasError(
        validate(),
        "Sprite.image names sprites/player.png, which does not exist relative to the prefab"));
    replaceIn(player, "sprites/player.png", "../sprites/player.png");
    // Only the prefab-relative spelling reaches the file. Lua uses the VFS root.
    replaceIn(player, "scripts/player.lua", "../scripts/player.lua");
    CHECK(hasError(validate(), "Script.path names ../scripts/player.lua, which does not exist "
                               "relative to the virtual root"));
    replaceIn(player, "../scripts/player.lua", "scripts/player.lua");
    REQUIRE(validate().ok());
    fs::remove_all(dir);
}

TEST_CASE("validate: prefab sound paths include FLAC and mixed case extensions") {
    obskur::scene::registerEngineTypes();
    const fs::path dir = freshProject("validate_sound_paths");
    const auto validate = [&] { return obskur::cook::validateProject(dir, OBSKUR_ENGINE_ASSETS); };
    for (const std::string name : {"bell.flac", "bell.WAV", "bell.OGG", "bell.Mp3"}) {
        CAPTURE(name);
        const auto sound = dir / name;
        std::ofstream(dir / "prefabs/Bell.json")
            << R"({"components":{"AudioSource":{"sound":"../)" << name << R"("}}})";
        CHECK(hasError(validate(), "AudioSource.sound names ../" + name));
        // The validator checks existence. Playback owns decoding.
        std::ofstream(sound) << "fixture";
        CHECK(validate().ok());
    }
    fs::remove_all(dir);
}

TEST_CASE("validate: custom prefab text keeps both search locations for sound files") {
    obskur::scene::registerEngineTypes();
    const fs::path dir = freshProject("validate_custom_sound");
    const auto validate = [&] { return obskur::cook::validateProject(dir, OBSKUR_ENGINE_ASSETS); };
    std::ofstream(dir / "prefabs/Horn.json")
        << R"({"components":{"CustomHorn":{"cue":"horn.FlaC","label":"Horn"}}})";
    CHECK(hasError(validate(), "CustomHorn.cue names horn.FlaC"));
    std::ofstream(dir / "horn.FlaC") << "fixture";
    CHECK(validate().ok());
    fs::rename(dir / "horn.FlaC", dir / "prefabs/horn.FlaC");
    CHECK(validate().ok());
    fs::remove_all(dir);
}
