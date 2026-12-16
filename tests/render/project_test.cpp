// Game projects (roadmap M11.1, ARCHITECTURE.md §16.1–16.2): game.json, and the sample project
// started the way obskur_player starts it, with the engine's assets under the project's.

#include "render_fixture.hpp"

#include "app/game_project.hpp"
#include "script/script_host.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"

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
