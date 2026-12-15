// Tiled maps in the engine (roadmap M4.4, ARCHITECTURE.md §13.1): the two-level map of the M2
// terrain test, painted in Tiled, loads to the same frame as the code-built map (the
// `terrain_two_level` golden); a second map shows Ground, Decor (an animated billboard torch),
// a painted cliff face and heroes spawned from prefabs.

#include "render_fixture.hpp"
#include "support/golden.hpp"
#include "terrain_tiles.hpp"

#include "gfx/debug.hpp"
#include "sim/assets/image.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/environment.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <ostream>
#include <string>

namespace {

using obskur::assets::Image;
using namespace obskur::test::tiles;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

const std::filesystem::path kFixtures =
    std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" / "fixtures";

bool sameTile(const Image& sheet, glm::ivec2 pos, const Image& tile) {
    for (int y = 0; y < tile.height; ++y) {
        for (int x = 0; x < tile.width; ++x) {
            const glm::u8vec4 a = sheet.at(pos.x + x, pos.y + y);
            const glm::u8vec4 b = tile.at(x, y);
            // Transparent texels may differ in colour.
            if (a.a == 0 && b.a == 0) continue;
            if (a != b) return false;
        }
    }
    return true;
}

} // namespace

TEST_CASE("Tiled fixtures: the tileset images hold the code-built terrain tiles") {
    auto engine = obskur::test::makeRenderEngine(kSky);
    const Tiles tiles(*engine);
    const auto tops = obskur::assets::loadPng(kFixtures / "tiled" / "tops.png");
    const auto cliffs = obskur::assets::loadPng(kFixtures / "tiled" / "cliffs.png");
    REQUIRE(tops);
    REQUIRE(cliffs);
    // tops.png: grass, grass, dirt, stone, moss; cliffs.png: south then east, left to single.
    const int topIds[] = {0, 1, 2, 3, 8};
    for (int i = 0; i < 5; ++i) {
        CHECK(sameTile(*tops, {32 * i, 0}, tiles.images[std::size_t(topIds[i])]));
    }
    for (int i = 0; i < 4; ++i) {
        CHECK(sameTile(*cliffs, {16 * i, 0}, tiles.images[std::size_t(4 + i)]));
        CHECK(sameTile(*cliffs, {16 * (4 + i), 0}, tiles.images[std::size_t(9 + i)]));
    }
}

TEST_CASE("golden: the two-level map loaded from Tiled matches the code-built map") {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, {-160.0f, -10.0f});
    obskur::gfx::resetDebugCounters();
    REQUIRE(engine->assets().vfs().mount(kFixtures));
    REQUIRE(engine->loadMap("tiled/two_level.tmj"));
    REQUIRE(engine->tiledMap() != nullptr);
    CHECK(engine->mapInstance().entities.empty());

    // The heroes of terrain_test.cpp, at the same places.
    const Image red = makeHero({220, 60, 60, 255});
    const Image blue = makeHero({60, 120, 220, 255});
    const Image yellow = makeHero({230, 200, 60, 255});
    const auto hero = [&](glm::vec3 foot, const Image& image) {
        const auto r = engine->atlas().add(image);
        REQUIRE(r.has_value());
        engine->debugSprites().push_back(obskur::billboardSprite(foot, {8, 23}, *r));
    };
    hero({64.0f, 100.0f, 0.0f}, red);
    hero({40.0f, 72.0f, 16.0f}, blue);
    hero({112.0f, 16.0f, 0.0f}, yellow);
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    CHECK(engine->terrain().stats().quads == 10 * 10 - 1 + 9 + 8);

    const auto golden = obskur::test::checkGolden("terrain_two_level", engine->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}

TEST_CASE("golden: a Tiled map with ground, decor, an animated torch, a painted face and heroes") {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, {-160.0f, -60.0f});
    obskur::gfx::resetDebugCounters();
    REQUIRE(engine->assets().vfs().mount(kFixtures));
    REQUIRE(engine->loadMap("tiled/features.tmj", {.prefabFolder = "tiled/prefabs"}));
    REQUIRE(engine->mapInstance().entities.size() == 2);
    engine->assets().waitAll();
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const auto golden = obskur::test::checkGolden("tiled_features", engine->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);

    // The torch on cell (1, 1) is drawn at columns −8..7, rows 8..23; its flame texel (7, 4)
    // changes colour when the 200 ms frame ends (step 12 at 60 Hz).
    const glm::ivec2 origin = engine->cameraView().origin;
    const auto at = [&](glm::ivec2 w) {
        return engine->lastTarget().at(w.x - origin.x, w.y - origin.y);
    };
    const glm::u8vec4 first = at({-1, 12});
    CHECK(first == glm::u8vec4(250, 200, 60, 255));
    REQUIRE(engine->step(12));
    CHECK(at({-1, 12}) == glm::u8vec4(250, 120, 40, 255));
}

TEST_CASE("golden: the demo_m4 map from the assets folder, with its hero, torches and fence") {
    // The M4 demo's map (roadmap M4.7) painted with the devart terrain sheet through an image
    // collection tileset; its prefabs load the hero's Aseprite sheet and the fence section.
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, {-116.0f, 80.0f});
    obskur::gfx::resetDebugCounters();
    REQUIRE(engine->assets().vfs().mount(OBSKUR_SOURCE_DIR "/assets"));
    REQUIRE(engine->loadMap("maps/demo_m4/demo_m4.tmj", {.prefabFolder = "maps/demo_m4/prefabs"}));
    CHECK(engine->mapInstance().entities.size() == 3); // the hero and two fence pieces
    engine->assets().waitAll();
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const auto golden = obskur::test::checkGolden("demo_m4_map", engine->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}

TEST_CASE("golden: the demo_m5 map at night, lit by its torch lights") {
    // The M5 demo's map (roadmap M5.8): the demo_m4 map with a Lights layer that puts a
    // flickering light on each torch tile, at night with six light bands.
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, {-116.0f, 80.0f});
    obskur::gfx::resetDebugCounters();
    REQUIRE(engine->assets().vfs().mount(OBSKUR_SOURCE_DIR "/assets"));
    REQUIRE(engine->loadMap("maps/demo_m5/demo_m5.tmj", {.prefabFolder = "maps/demo_m4/prefabs"}));
    CHECK(engine->mapInstance().entities.size() == 7); // the hero, two fence pieces, four lights
    obskur::scene::Environment& env = engine->scene().environment();
    env.lit = true;
    env.timeOfDay = 23.0f;
    env.ambient = 0.18f;
    env.lightBands = 6;
    engine->assets().waitAll();
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    CHECK(engine->renderStats().lights >= 2);
    const auto golden = obskur::test::checkGolden("demo_m5_night", engine->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}
