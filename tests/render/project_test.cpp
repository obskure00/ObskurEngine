// Game projects (roadmap M11.1, ARCHITECTURE.md §16.1–16.2): game.json, and the sample project
// started the way obskur_player starts it, with the engine's assets under the project's.

#include "render_fixture.hpp"

#include "app/game_project.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/stats/skills.hpp"
#include "rpg/stats/status.hpp"
#include "script/script_host.hpp"
#include "sim/anim/animator.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include <algorithm>
#include <cstdint>
#include <filesystem>

#include <SDL3/SDL_scancode.h>

#include <doctest/doctest.h>

#include <fstream>
#include <iterator>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>

namespace scene = obskur::scene;

TEST_CASE("game.json: fields, defaults and errors") {
    std::string error;
    const auto m = obskur::parseManifest(R"({
        "title": "Test", "version": "1.2.0", "resolution": [320, 180],
        "startMap": "maps/a.tmj", "startSpawn": "door", "player": "prefabs/P.json",
        "environment": "environments/dusk.json", "startScript": "scripts/s.lua",
        "locales": ["en"]})",
                                         &error);
    REQUIRE_MESSAGE(m, error);
    CHECK(m->title == "Test");
    CHECK(m->version == "1.2.0");
    CHECK(m->resolution == glm::ivec2(320, 180));
    CHECK(m->startMap == "maps/a.tmj");
    CHECK(m->startSpawn == "door");
    CHECK(m->player == "prefabs/P.json");
    CHECK(m->prefabs == "prefabs");
    CHECK(m->environment == "environments/dusk.json");
    CHECK(m->startScript == "scripts/s.lua");

    const auto d = obskur::parseManifest(R"({"startMap": "m.tmj"})");
    REQUIRE(d);
    CHECK(d->resolution == glm::ivec2(240, 135));
    CHECK(d->startSpawn.empty());

    CHECK_FALSE(obskur::parseManifest("{}", &error));
    CHECK(error == "startMap is missing");
    CHECK_FALSE(obskur::parseManifest(R"({"startMap": 3})", &error));
    CHECK(error == "startMap: not a string");
    CHECK_FALSE(obskur::parseManifest(R"({"startMap": "m", "resolution": [0, 2]})", &error));
    CHECK_FALSE(obskur::parseManifest("not json", &error));
}

TEST_CASE("the minimal project starts: its map, its player at the spawn, its scripts") {
    const std::string root = std::string(OBSKUR_SOURCE_DIR) + "/tests/projects/minimal";
    std::string error;
    const std::string text = [&] {
        std::ifstream in(root + "/game.json", std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    }();
    const auto manifest = obskur::parseManifest(text, &error);
    REQUIRE_MESSAGE(manifest, error);

    auto engine = obskur::test::makeRenderEngine(obskur::test::RenderEngineDesc{
        .clearColor = {0.1f, 0.1f, 0.1f, 1.0f}, .window = {240, 135}, .resolution = {240, 135}});
    REQUIRE(engine->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));
    REQUIRE(engine->assets().vfs().mount(root));
    REQUIRE_MESSAGE(obskur::startProject(*engine, *manifest, &error), error);

    auto& reg = engine->scene().registry();
    entt::entity player = entt::null;
    for (const entt::entity e : reg.view<scene::PlayerControl>()) player = e;
    REQUIRE(player != entt::null);
    CHECK_FALSE(reg.any_of<obskur::rpg::Stats, obskur::rpg::Statuses>(player));
    const auto spawn = engine->spawnPoint("start");
    REQUIRE(spawn);
    CHECK(reg.get<scene::Transform>(player).x == doctest::Approx(spawn->x));
    CHECK(reg.get<scene::Transform>(player).y == doctest::Approx(spawn->y));
    CHECK(reg.get<scene::Name>(player).name == "Player");

    REQUIRE(engine->step(2));
    engine->assets().waitAll();
    REQUIRE(engine->step(1));
    CHECK(engine->scriptLine() == "Minimal"); // the start script's intro
    CHECK(engine->scripts()->instanceCount() == 2);  // the player and the beacon
    CHECK(engine->scripts()->failedCount() == 0);
    CHECK(engine->renderStats().sprites >= 1);

    // The stock player control moves the player.
    const float x0 = reg.get<scene::Transform>(player).x;
    engine->inputDevices().keyDown(SDL_SCANCODE_RIGHT);
    REQUIRE(engine->step(20));
    engine->inputDevices().keyUp(SDL_SCANCODE_RIGHT);
    CHECK(reg.get<scene::Transform>(player).x != doctest::Approx(x0));

    // A missing spawn is an error.
    auto broken = *manifest;
    broken.startSpawn = "nowhere";
    CHECK_FALSE(obskur::startProject(*engine, broken, &error));
    CHECK(error.find("nowhere") != std::string::npos);
}

TEST_CASE("an object removed for good is still gone when its map loads again") {
    auto engine = obskur::test::makeRenderEngine(obskur::test::RenderEngineDesc{
        .clearColor = {0.1f, 0.1f, 0.1f, 1.0f}, .window = {240, 135}, .resolution = {240, 135}});
    REQUIRE(engine->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));
    REQUIRE(
        engine->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/tests/projects/minimal"));
    const auto find = [&](std::string_view name) {
        auto& reg = engine->scene().registry();
        for (const auto [e, n] : reg.view<scene::Name>().each()) {
            if (n.name == name) return e;
        }
        return entt::entity{entt::null};
    };
    REQUIRE(engine->loadMap("maps/start.tmj"));
    entt::entity beacon = find("beacon");
    REQUIRE(beacon != entt::null);
    REQUIRE(engine->scene().registry().all_of<scene::PersistentId>(beacon));
    const std::uint32_t map = engine->scene().registry().get<scene::PersistentId>(beacon).map;

    // Lua turns the beacon's light down for good; then the beacon is taken.
    REQUIRE(engine->step(1));
    CHECK(engine->runConsoleLine("world.set_flag('beacon.taken', true)"));
    auto& world = engine->world();
    CHECK(world.setPersistentField(engine->scene().registry(), beacon, "Light", "radius",
                                   scene::FieldValue::ofNumber(12.0)));
    REQUIRE(engine->loadMap("maps/start.tmj")); // the map again: the radius stays
    beacon = find("beacon");
    REQUIRE(beacon != entt::null);
    CHECK(engine->scene().registry().get<scene::Light>(beacon).radius == 12.0f);
    CHECK(world.removeForGood(engine->scene(), beacon));
    REQUIRE(engine->step(1));
    CHECK(find("beacon") == entt::null);
    world.recordSpawn(map, "prefabs/Beacon.json", {72.0f, 72.0f, 0.0f});

    REQUIRE(engine->loadMap("maps/start.tmj"));
    CHECK(find("beacon") == entt::null); // still gone
    CHECK(find("Beacon") != entt::null); // the persistent spawn, named after its prefab
    CHECK(world.flag("beacon.taken"));
    const double before = world.playSeconds();
    REQUIRE(engine->step(30));
    CHECK(world.playSeconds() == doctest::Approx(before + 0.5).epsilon(0.01)); // the world clock
}

TEST_CASE("the template's door and sign use the player controller's interaction (M12.3)") {
    const std::string root = std::string(OBSKUR_SOURCE_DIR) + "/templates/project";
    std::string error;
    const std::string text = [&] {
        std::ifstream in(root + "/game.json", std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    }();
    const auto manifest = obskur::parseManifest(text, &error);
    REQUIRE_MESSAGE(manifest, error);
    auto engine = obskur::test::makeRenderEngine(obskur::test::RenderEngineDesc{
        .clearColor = {0.1f, 0.1f, 0.1f, 1.0f}, .window = {240, 135}, .resolution = {240, 135}});
    REQUIRE(engine->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));
    REQUIRE(engine->assets().vfs().mount(root));
    REQUIRE_MESSAGE(obskur::startProject(*engine, *manifest, &error), error);
    REQUIRE(engine->step(2));
    engine->assets().waitAll();

    auto& reg = engine->scene().registry();
    entt::entity player = entt::null;
    for (const entt::entity e : reg.view<obskur::rpg::PlayerController>()) player = e;
    REQUIRE(player != entt::null);
    entt::entity door = entt::null;
    for (const auto [e, n] : reg.view<scene::Name>().each()) {
        if (n.name == "door") door = e;
    }
    REQUIRE(door != entt::null);
    CHECK(reg.get<obskur::rpg::Interactable>(door).kind == "door");
    const auto terrace = engine->spawnPoint("terrace");
    REQUIRE(terrace);

    // Below the door, then a step towards it (screen up faces north, towards the door).
    const auto& doorAt = reg.get<scene::Transform>(door);
    engine->scene().teleport(player, {doorAt.x, doorAt.y + 8.0f, doorAt.z});
    engine->inputDevices().keyDown(SDL_SCANCODE_UP);
    REQUIRE(engine->step(1));
    engine->inputDevices().keyUp(SDL_SCANCODE_UP);
    REQUIRE(engine->step(1));
    CHECK(reg.get<obskur::rpg::PlayerController>(player).focus == door);
    engine->inputDevices().keyDown(SDL_SCANCODE_E);
    REQUIRE(engine->step(1));
    engine->inputDevices().keyUp(SDL_SCANCODE_E);
    REQUIRE(engine->step(3));
    const auto& at = reg.get<scene::Transform>(player);
    CHECK(at.x == doctest::Approx(terrace->x));
    CHECK(at.y == doctest::Approx(terrace->y));
    CHECK(engine->scripts()->failedCount() == 0);

    // The sign says its text.
    entt::entity sign = entt::null;
    for (const auto [e, n] : reg.view<scene::Name>().each()) {
        if (n.name == "sign") sign = e;
    }
    REQUIRE(sign != entt::null);
    const auto& signAt = reg.get<scene::Transform>(sign);
    engine->scene().teleport(player, {signAt.x, signAt.y + 8.0f, signAt.z});
    engine->inputDevices().keyDown(SDL_SCANCODE_UP);
    REQUIRE(engine->step(1));
    engine->inputDevices().keyUp(SDL_SCANCODE_UP);
    REQUIRE(engine->step(1));
    CHECK(reg.get<obskur::rpg::PlayerController>(player).focus == sign);
    engine->inputDevices().keyDown(SDL_SCANCODE_E);
    REQUIRE(engine->step(1));
    engine->inputDevices().keyUp(SDL_SCANCODE_E);
    REQUIRE(engine->step(2));
    CHECK(engine->scriptLine() == "@sign.welcome");
    CHECK(engine->scripts()->failedCount() == 0);

    // A stock lever with a world flag: pulling it flips the flag and mirrors the sprite.
    const glm::vec3 leverAt{signAt.x + 24.0f, signAt.y, signAt.z};
    const entt::entity lever = engine->spawnPrefab("prefabs/Lever.json", leverAt, &error);
    REQUIRE_MESSAGE(lever != entt::null, error);
    reg.get<obskur::rpg::Lever>(lever).flag = "gate.open";
    engine->scene().teleport(player, {leverAt.x, leverAt.y + 8.0f, leverAt.z});
    engine->inputDevices().keyDown(SDL_SCANCODE_UP);
    REQUIRE(engine->step(1));
    engine->inputDevices().keyUp(SDL_SCANCODE_UP);
    REQUIRE(engine->step(1));
    CHECK(reg.get<obskur::rpg::PlayerController>(player).focus == lever);
    CHECK_FALSE(engine->world().flag("gate.open"));
    engine->inputDevices().keyDown(SDL_SCANCODE_E);
    REQUIRE(engine->step(1));
    engine->inputDevices().keyUp(SDL_SCANCODE_E);
    REQUIRE(engine->step(2));
    CHECK(engine->world().flag("gate.open"));
    CHECK(reg.get<obskur::rpg::Lever>(lever).on);
    CHECK(reg.get<scene::Sprite>(lever).flip == 1);
    CHECK(engine->scripts()->failedCount() == 0);
}

TEST_CASE("project system preflight fails before touching the map or the native scheduler") {
    using namespace obskur;
    auto e = test::makeRenderEngine({.window = {240, 135}, .resolution = {240, 135}});
    REQUIRE(e->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));
    REQUIRE(e->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/tests/projects/minimal"));
    auto manifest = parseManifest(*e->assets().vfs().readText("game.json"));
    REQUIRE(manifest);
    std::string why;
    auto& systems = e->scene().systems();
    const auto count = systems.size();
    manifest->systems.statuses = true;
    CHECK_FALSE(startProject(*e, *manifest, &why));
    CHECK(why == "systems.statuses requires systems.stats");
    manifest->systems.stats = true;
    CHECK_FALSE(startProject(*e, *manifest, &why));
    CHECK(why.find("data/stats") != std::string::npos);
    CHECK(systems.size() == count);
    CHECK_FALSE(e->tiledMap());
    auto expected = count;
    SUBCASE("a malformed record identifies the source file") {
        namespace fs = std::filesystem;
        const auto root = fs::temp_directory_path() / "obskur_render_tests" / "bad_stats";
        fs::remove_all(root);
        fs::create_directories(root / "data/stats");
        std::ofstream(root / "data/stats/broken.json") << "{";
        REQUIRE(e->assets().vfs().mount(root));
        CHECK_FALSE(startProject(*e, *manifest, &why));
        CHECK(why.find("broken.json") != std::string::npos);
        CHECK(systems.size() == count);
        CHECK_FALSE(e->tiledMap());
    }
    SUBCASE("stats already installed") {
        ++expected;
        rpg::addStatSystems(e->scene());
        CHECK_FALSE(startProject(*e, *manifest, &why));
        CHECK(why.find("existing gameplay system: stats") != std::string::npos);
    }
    SUBCASE("statuses already installed") {
        ++expected;
        rpg::addStatusSystems(e->scene());
        CHECK_FALSE(startProject(*e, *manifest, &why));
        CHECK(why.find("existing gameplay system: status") != std::string::npos);
    }
    CHECK(systems.size() == expected);
    CHECK_FALSE(e->tiledMap());
}

TEST_CASE("stock project installs status ticks before stats and retains empty effects on load") {
    using namespace obskur;
    namespace fs = std::filesystem;
    auto root = fs::temp_directory_path() / "obskur_render_tests" / "project_runtime";
    fs::remove_all(root);
    fs::create_directories(root / "data/statuses");
    std::ofstream(root / "data/statuses/test.json")
        << R"({"poison":{"tickStat":"hp","tickInterval":0.1,"duration":0.15,"tickAmount":-3}})";
    auto e = test::makeRenderEngine(
        {.window = {240, 135}, .resolution = {240, 135}, .prefPath = (root / "prefs").string()});
    const auto src = fs::path(OBSKUR_SOURCE_DIR);
    REQUIRE(e->assets().vfs().mount(src / "assets"));
    REQUIRE(e->assets().vfs().mount(src / "games/sample"));
    REQUIRE(e->assets().vfs().mount(root));
    auto manifest = parseManifest(*e->assets().vfs().readText("game.json"));
    REQUIRE(manifest);
    manifest->systems = {.stats = true, .statuses = true};
    std::string why;
    REQUIRE_MESSAGE(startProject(*e, *manifest, &why), why);
    auto names = e->scene().systems().names(scene::Phase::Gameplay);
    CHECK(std::ranges::count(names, "status") == 1);
    CHECK(std::ranges::count(names, "stats") == 1);
    CHECK(std::ranges::find(names, "status") < std::ranges::find(names, "stats"));
    e->uiStack().pop();
    REQUIRE(e->saveSlot("slot1"));
    REQUIRE(e->loadSlot("slot1"));
    REQUIRE(e->players().size() == 1);
    auto player = e->players().front();
    auto& reg = e->scene().registry();
    REQUIRE(reg.all_of<rpg::Statuses, rpg::Stats>(player));
    auto& block = reg.get<rpg::Stats>(player).block;
    auto& effects = reg.get<rpg::Statuses>(player).effects;
    REQUIRE(effects.apply(block, "poison") == rpg::ApplyResult::Applied);
    CHECK(block.current("hp") == doctest::Approx(30));
    REQUIRE(e->step(12));
    CHECK(block.current("hp") == doctest::Approx(27));
    CHECK(effects.active().empty());
}

TEST_CASE("skills run on stats alone without a combat runtime") {
    using namespace obskur;
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    auto e = test::makeRenderEngine({.window = {240, 135}, .resolution = {240, 135}});
    REQUIRE(e->assets().vfs().mount(src / "assets"));
    REQUIRE(e->assets().vfs().mount(src / "games/sample"));
    REQUIRE(e->assets().vfs().mount(src / "tests/projects/minimal"));
    REQUIRE(e->assets().vfs().mount(src / "tests/fixtures/skills"));
    auto manifest = parseManifest(*e->assets().vfs().readText("game.json"));
    REQUIRE(manifest);
    manifest->systems = {.stats = true, .skills = true};
    std::string why;
    REQUIRE_MESSAGE(startProject(*e, *manifest, &why), why);
    REQUIRE(e->skills());
    CHECK_FALSE(e->projectActors());
    REQUIRE(e->players().size() == 1);
    auto stats = [&]() -> rpg::StatBlock& {
        return e->scene().registry().get<rpg::Stats>(e->players().front()).block;
    };
    REQUIRE(stats().addExperience(400, rpg::Progression{}) == 4);
    for (auto id : {"aim", "vigor", "mastery"})
        REQUIRE(e->skills()->learn(stats(), id) == rpg::SkillResult::Changed);
    auto saved = e->saveData();
    REQUIRE(e->restoreData(saved));
    REQUIRE(e->skills());
    REQUIRE(e->players().size() == 1);
    CHECK(stats().get("attack") == 13);
    CHECK(stats().get("hp") == 35);
    CHECK(e->skills()->refund(stats(), "mastery") == rpg::SkillResult::Changed);
    CHECK(e->skills()->available(stats()).value() == 2);
}

TEST_CASE("stock project installs stats without a title screen or status effects") {
    using namespace obskur;
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    auto e = test::makeRenderEngine({.window = {240, 135}, .resolution = {240, 135}});
    REQUIRE(e->assets().vfs().mount(src / "assets"));
    REQUIRE(e->assets().vfs().mount(src / "games/sample"));
    REQUIRE(e->assets().vfs().mount(src / "tests/projects/minimal"));
    auto manifest = parseManifest(*e->assets().vfs().readText("game.json"));
    REQUIRE(manifest);
    REQUIRE_FALSE(manifest->titleScreen);
    manifest->systems.stats = true;
    std::string why;
    REQUIRE_MESSAGE(startProject(*e, *manifest, &why), why);
    REQUIRE(e->players().size() == 1);
    auto player = e->players().front();
    auto& reg = e->scene().registry();
    REQUIRE(reg.all_of<rpg::Stats>(player));
    CHECK_FALSE(reg.all_of<rpg::Statuses>(player));
    auto names = e->scene().systems().names(scene::Phase::Gameplay);
    CHECK(std::ranges::count(names, "stats") == 1);
    CHECK(std::ranges::count(names, "status") == 0);
}

namespace {
constexpr const char* kSlash = R"({ "frames": [
   { "frame": { "x": 0, "y": 0, "w": 16, "h": 24 }, "duration": 100 },
   { "frame": { "x": 16, "y": 0, "w": 16, "h": 24 }, "duration": 100 },
   { "frame": { "x": 32, "y": 0, "w": 16, "h": 24 }, "duration": 100 } ],
 "meta": { "image": "slash.png",
   "frameTags": [ { "name": "slash_e", "from": 0, "to": 2, "direction": "forward", "repeat":"1",
                    "data": "1:ability:active 1:hitbox:on 2:hitbox:off 2:ability:recovery" } ],
   "slices": [
     { "name": "pivot", "keys": [ { "frame": 0, "bounds": { "x": 7, "y": 22, "w": 2, "h": 2 },
                                    "pivot": { "x": 1, "y": 1 } } ] },
     { "name": "hit:blade", "keys": [ { "frame": 0,
                                        "bounds": { "x": 9, "y": 10, "w": 7, "h": 6 } } ] } ] } })";

struct CombatLog {
    std::vector<obskur::rpg::Damaged> hits;
    void record(const obskur::rpg::Damaged& event) { hits.push_back(event); }
};
} // namespace

TEST_CASE("project combat binds the sword clip and projectile to the stock HUD and damage events") {
    using namespace obskur;
    namespace fs = std::filesystem;
    const auto src = fs::path(OBSKUR_SOURCE_DIR);
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "combat_project";
    fs::remove_all(root);
    fs::create_directories(root / "prefabs");
    auto data = [&](const char* folder, const char* text) {
        fs::create_directories(root / "data" / folder);
        std::ofstream(root / "data" / folder / "base.json") << text;
    };
    data(
        "stats",
        R"({"hp":{"value":30,"resource":true},"attack":{"value":6},"mp":{"value":10,"resource":true}})");
    data("factions", R"({"party":{"neutral":"civilian"},"civilian":{},"foe":{}})");
    data("abilities", R"({"slash":{"effects":"hitbox","clip":"slash","cost":"mp 2"},
        "cast":{"effects":"projectile","projectile":"bolt","cost":"mp 5","startup":0}})");
    data("projectiles",
         R"({"bolt":{"speed":90,"radius":1,"power":150,"prefab":"prefabs/Bolt.json"}})");
    data("combat", R"({"rules":{"knockback":0,"knockbackHop":0,"hitstop":0,"shake":0}})");
    fs::copy_file(src / "tests/fixtures/aseprite/hero.png", root / "slash.png");
    std::ofstream(root / "slash.json") << kSlash;
    std::ofstream(root / "prefabs/Bolt.json") << R"({"components":{"Name":{"name":"bolt"}}})";
    std::ofstream(root / "prefabs/Player.json") << R"({"components":{
       "PlayerController":{"facing":"East"},"Body":{"radius":1},"Sprite":{},
       "Animator":{"direction":"E","sheet":"../slash.json"},"Attacker":{},"Hurtbox":{},"Faction":{"id":"party"},
       "Abilities":{"known":"slash cast","bindings":"attack slash, dodge cast"}}})";
    CombatLog log;
    auto e = test::makeRenderEngine({.window = {240, 135}, .resolution = {240, 135}});
    REQUIRE(e->assets().vfs().mount(src / "assets"));
    REQUIRE(e->assets().vfs().mount(src / "tests/projects/minimal"));
    REQUIRE(e->assets().vfs().mount(root));
    auto manifest = parseManifest(*e->assets().vfs().readText("game.json"));
    REQUIRE(manifest);
    manifest->startScript.clear();
    manifest->systems = {.stats = true, .statuses = true, .combat = true};
    std::string why;
    SUBCASE("a native hitbox callback prevents double installation") {
        e->scene().systems().add(scene::Phase::Combat, "hitboxes", [](scene::SystemContext&) {});
        REQUIRE_FALSE(startProject(*e, *manifest, &why));
        CHECK(why.find("hitboxes") != std::string::npos);
        CHECK_FALSE(e->tiledMap());
    }
    SUBCASE("an unknown input action prevents play") {
        std::ofstream(root / "prefabs/Player.json") << R"({"components":{"PlayerController":{},
            "Abilities":{"known":"cast","bindings":"absent cast"}}})";
        REQUIRE_FALSE(startProject(*e, *manifest, &why));
        CHECK(why.find("unknown action absent") != std::string::npos);
    }
    SUBCASE("a player cannot cast with an undeclared faction") {
        std::ofstream(root / "prefabs/Player.json") << R"({"components":{"PlayerController":{},
            "Faction":{"id":"absent"},"Abilities":{"known":"cast","bindings":"attack cast"}}})";
        REQUIRE_FALSE(startProject(*e, *manifest, &why));
        CHECK(why.find("Faction from data/factions") != std::string::npos);
    }
    SUBCASE("a melee loadout needs hitbox components") {
        std::ofstream(root / "prefabs/Player.json") << R"({"components":{"PlayerController":{},
            "Faction":{"id":"party"},"Abilities":{"known":"slash","bindings":"attack slash"}}})";
        REQUIRE_FALSE(startProject(*e, *manifest, &why));
        CHECK(why.find("requires Attacker, Animator and Sprite") != std::string::npos);
    }
    SUBCASE("a projectile cannot silently lose its prefab") {
        fs::remove(root / "prefabs/Bolt.json");
        REQUIRE_FALSE(startProject(*e, *manifest, &why));
        CHECK(why.find("missing prefab prefabs/Bolt.json") != std::string::npos);
        CHECK_FALSE(e->tiledMap());
    }
    SUBCASE("a title screen keeps the runtime library") {
        manifest->titleScreen = true;
        REQUIRE_MESSAGE(startProject(*e, *manifest, &why), why);
        REQUIRE(e->hud().abilities);
        CHECK(e->hud().abilities->find("slash"));
    }
    SUBCASE("gameplay and teardown") {
        REQUIRE_MESSAGE(startProject(*e, *manifest, &why), why);
        auto& world = e->scene();
        auto& reg = world.registry();
        auto names = world.systems().names(scene::Phase::Gameplay);
        auto position = [&](std::string_view name) { return std::ranges::find(names, name); };
        CHECK(position("stats") < position("player controller"));
        CHECK(position("player controller") < position("abilities"));
        CHECK(position("abilities") < position("combat"));
        CHECK(position("combat") != names.end());
        CHECK(std::ranges::count(world.systems().names(scene::Phase::Combat), "hitboxes") == 1);
        world.events().sink<rpg::Damaged>().connect<&CombatLog::record>(log);
        REQUIRE(e->players().size() == 1);
        const auto hero = e->players().front();
        e->assets().waitAll();
        REQUIRE(e->assets().state(reg.get<anim::Animator>(hero).sheet) ==
                assets::AssetState::Ready);
        const auto foot = reg.get<scene::Transform>(hero);
        auto target = [&](const char* id, float ahead, float side) {
            const auto t = world.spawn(
                {foot.x + 0.707107f * (ahead + side), foot.y + 0.707107f * (side - ahead), foot.z});
            physics::Body body;
            body.radius = 0.6f;
            reg.emplace<physics::Body>(t, body);
            reg.emplace<rpg::Faction>(t, rpg::Faction{id});
            reg.emplace<rpg::Hurtbox>(t);
            auto copy = reg.get<rpg::Stats>(hero);
            reg.emplace<rpg::Stats>(t, std::move(copy));
            return t;
        };
        // The blade reaches 7.5 screen pixels (5.30 ground units). Both
        // hostiles stand on the firing line, only the closer one is in sword range.
        auto enemy = target("foe", 4.5f, 0);
        auto distant = target("foe", 8, 0);
        auto ally = target("party", 3, 0);
        auto neutral = target("civilian", 4, 2);
        auto hp = [&](entt::entity actor) {
            return reg.get<rpg::Stats>(actor).block.current("hp");
        };
        auto press = [&](std::uint16_t key) {
            e->inputDevices().keyDown(key);
            REQUIRE(e->step(1));
            e->inputDevices().keyUp(key);
        };
        press(SDL_SCANCODE_J);
        REQUIRE(reg.get<rpg::Abilities>(hero).eventDriven);
        REQUIRE(e->step(3));
        CHECK(log.hits.empty());
        REQUIRE(e->step(4));
        CHECK(reg.get<rpg::Attacker>(hero).swinging);
        CHECK(reg.get<rpg::Abilities>(hero).phase == rpg::AbilityPhase::Active);
        REQUIRE(e->step(28));
        REQUIRE(log.hits.size() == 1);
        CHECK(log.hits[0].target == enemy);
        CHECK(log.hits[0].amount == 6);
        CHECK(hp(enemy) == 24);
        REQUIRE(e->lastHud().bars.size() == 2);
        CHECK(e->lastHud().bars[1] == doctest::Approx(0.8));
        CHECK(e->lastHud().abilityBoxes.size() == 2);
        press(SDL_SCANCODE_K);
        const auto shots = reg.view<rpg::Projectile>();
        REQUIRE_FALSE(shots.empty());
        CHECK(reg.get<scene::Name>(*shots.begin()).name == "bolt");
        REQUIRE(e->step(36));
        REQUIRE(log.hits.size() == 2);
        CHECK(log.hits[1].target == enemy);
        CHECK(log.hits[1].amount == 9);
        CHECK(hp(enemy) == 30 - log.hits[0].amount - log.hits[1].amount);
        CHECK(hp(distant) == 30);
        CHECK(hp(ally) == 30);
        CHECK(hp(neutral) == 30);
        CHECK(e->lastHud().bars.at(1) == doctest::Approx(0.3));
        press(SDL_SCANCODE_K);
        REQUIRE(e->step(35));
        CHECK(log.hits.size() == 2);
        CHECK(reg.get<rpg::Stats>(hero).block.current("mp") == 3);
        e->setScene(std::make_unique<scene::Scene>(scene::SceneDesc{}));
        CHECK_FALSE(e->hud().abilities);
        REQUIRE(e->step(1));
    }
}

TEST_CASE("the player rejects an invalid descriptor before window setup") {
    const auto desc = obskur::playerMain({}, nullptr);
    CHECK(desc.startupFailed);
    CHECK_FALSE(desc.start);
    CHECK_FALSE(obskur::Engine::create(desc, {.hidden = true}));
}

TEST_CASE("native hooks can fail startup before or after installing the scene") {
    const std::string root = std::string(OBSKUR_SOURCE_DIR) + "/tests/projects/minimal";
    auto engine = obskur::test::makeRenderEngine(obskur::test::RenderEngineDesc{
        .clearColor = {0.1f, 0.1f, 0.1f, 1.0f}, .window = {240, 135}, .resolution = {240, 135}});
    REQUIRE(engine->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));
    REQUIRE(engine->assets().vfs().mount(root));
    REQUIRE_FALSE(engine->startupFailed());
    SUBCASE("start declines the project") {
        const auto desc = obskur::playerMain(
            {},
            [](obskur::GameModule& module) {
                module.start = [](obskur::Engine& e) { e.failStartup(); };
                module.sceneReady = [](obskur::Engine&) {
                    FAIL("sceneReady ran after startup failed");
                };
            },
            root);
        REQUIRE_FALSE(desc.startupFailed);
        REQUIRE(desc.start);
        desc.start(*engine);
        CHECK(engine->startupFailed());
        CHECK(engine->tiledMap() == nullptr);
    }
    SUBCASE("sceneReady declines the installed scene") {
        const auto desc = obskur::playerMain(
            {},
            [](obskur::GameModule& module) {
                module.sceneReady = [](obskur::Engine& e) { e.failStartup(); };
            },
            root);
        REQUIRE_FALSE(desc.startupFailed);
        REQUIRE(desc.start);
        desc.start(*engine);
        CHECK(engine->startupFailed());
        CHECK(engine->tiledMap() != nullptr);
    }
}
