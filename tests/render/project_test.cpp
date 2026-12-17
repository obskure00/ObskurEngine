// Game projects (roadmap M11.1, ARCHITECTURE.md §16.1–16.2): game.json, and the sample project
// started the way obskur_player starts it, with the engine's assets under the project's.

#include "render_fixture.hpp"

#include "app/game_project.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/stats/status.hpp"
#include "script/script_host.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include <algorithm>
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
        return;
    }
    SUBCASE("stats already installed") {
        rpg::addStatSystems(e->scene());
        CHECK_FALSE(startProject(*e, *manifest, &why));
        CHECK(why.find("existing gameplay system: stats") != std::string::npos);
    }
    SUBCASE("statuses already installed") {
        rpg::addStatusSystems(e->scene());
        CHECK_FALSE(startProject(*e, *manifest, &why));
        CHECK(why.find("existing gameplay system: status") != std::string::npos);
    }
    CHECK(systems.size() == count + 1);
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
