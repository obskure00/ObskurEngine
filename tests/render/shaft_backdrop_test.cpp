// Light shafts and backdrop layers (roadmap M7.5, ARCHITECTURE.md §9.10): shafts add banded
// light that fades with the sun and hides behind nearer surfaces; backdrops fill the background
// at maximum depth with parallax, in order, and never cover the scene.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "core/projection.hpp"
#include "gfx/debug.hpp"
#include "sim/scene/atmosphere.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/reflect.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <memory>

namespace {

using obskur::assets::Image;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

std::unique_ptr<obskur::Engine> litScene(float hour) {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    obskur::gfx::resetDebugCounters();
    obskur::test::lit::build(*engine);
    obskur::scene::Environment& env = engine->scene().environment();
    env.lit = true;
    env.timeOfDay = hour;
    env.lightBands = 6;
    return engine;
}

entt::entity addShaft(obskur::Engine& engine, glm::vec3 foot, obskur::scene::LightShaft shaft) {
    auto& scene = engine.scene();
    const entt::entity e = scene.spawn(foot);
    scene.registry().emplace<obskur::scene::LightShaft>(e, shaft);
    return e;
}

// Two shafts on the open ground west of the plateau.
void addShafts(obskur::Engine& engine) {
    addShaft(engine, {24.0f, 56.0f, 0.0f}, {.intensity = 0.5f, .width = 14.0f, .length = 70.0f});
    addShaft(engine, {8.0f, 104.0f, 0.0f},
             {.intensity = 0.4f, .width = 10.0f, .length = 60.0f, .slant = 0.35f});
}

// The target pixel showing a projected world point.
glm::ivec2 pixelOf(glm::vec3 p) {
    return glm::ivec2(glm::floor(obskur::project(p) - obskur::test::lit::kCameraTopLeft));
}

int luma(glm::u8vec4 c) {
    return 2 * c.r + 5 * c.g + c.b;
}

int differing(const Image& a, const Image& b) {
    int n = 0;
    for (int y = 0; y < a.height; ++y) {
        for (int x = 0; x < a.width; ++x) n += a.at(x, y) != b.at(x, y) ? 1 : 0;
    }
    return n;
}

std::uint32_t addImage(obskur::Engine& engine, const Image& image) {
    const auto region = engine.atlas().add(image);
    REQUIRE(region.has_value());
    engine.spriteImages().push_back(*region);
    return static_cast<std::uint32_t>(engine.spriteImages().size() - 1);
}

// A far layer: a sky of vertical colour bands, 16 × 40, repeated across.
Image farSky() {
    Image image(16, 40);
    for (int y = 0; y < 40; ++y) {
        for (int x = 0; x < 16; ++x) {
            const auto shade = static_cast<std::uint8_t>(40 + y * 3);
            image.set(x, y,
                      {shade, static_cast<std::uint8_t>(shade / 2 + 30),
                       static_cast<std::uint8_t>(110 + x * 4), 255});
        }
    }
    return image;
}

// A near layer: dark hills, 48 × 24, open sky (holes) above them.
Image hills() {
    Image image(48, 24, {0, 0, 0, 0});
    for (int x = 0; x < 48; ++x) {
        const int top = 10 + static_cast<int>(6.0 * std::sin(x * 0.26));
        for (int y = top; y < 24; ++y) image.set(x, y, {30, 45, 40, 255});
    }
    return image;
}

void addBackdrops(obskur::Engine& engine) {
    auto& reg = engine.scene().registry();
    const entt::entity far = reg.create();
    reg.emplace<obskur::scene::Backdrop>(
        far, obskur::scene::Backdrop{.image = addImage(engine, farSky()),
                                     .offset = {0.0f, 0.0f},
                                     .parallax = {0.25f, 0.0f},
                                     .repeatY = true,
                                     .order = 0});
    const entt::entity near = reg.create();
    reg.emplace<obskur::scene::Backdrop>(near,
                                         obskur::scene::Backdrop{.image = addImage(engine, hills()),
                                                                 .offset = {0.0f, 30.0f},
                                                                 .parallax = {0.5f, 0.0f},
                                                                 .order = 1});
}

} // namespace

TEST_CASE("golden: light shafts add banded light in the afternoon sun") {
    auto engine = litScene(15.0f);
    REQUIRE(engine->step(1));
    const Image plain = engine->lastTarget();
    addShafts(*engine);
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const Image& lit = engine->lastTarget();
    const auto golden =
        obskur::test::checkGolden("shafts", lit, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    int brighter = 0;
    int darker = 0;
    for (int y = 0; y < lit.height; ++y) {
        for (int x = 0; x < lit.width; ++x) {
            const int d = luma(lit.at(x, y)) - luma(plain.at(x, y));
            brighter += d > 0 ? 1 : 0;
            darker += d < 0 ? 1 : 0;
        }
    }
    CHECK(brighter > 300);
    CHECK(darker == 0); // shafts only add light
}

TEST_CASE("light shafts fade with the sun unless they don't follow it") {
    auto engine = litScene(23.0f);
    engine->scene().environment().moonIntensity = 0.4f;
    REQUIRE(engine->step(1));
    const Image night = engine->lastTarget();
    addShafts(*engine);
    REQUIRE(engine->step(1));
    CHECK(differing(night, engine->lastTarget()) == 0); // no sun, no shafts
    addShaft(*engine, {24.0f, 120.0f, 0.0f},
             {.intensity = 0.6f, .noise = 0.0f, .followSun = false}); // a lamp's glow
    REQUIRE(engine->step(1));
    CHECK(differing(night, engine->lastTarget()) > 50);
}

TEST_CASE("a light shaft hides behind surfaces in front of it") {
    auto engine = litScene(15.0f);
    REQUIRE(engine->step(1));
    const Image plain = engine->lastTarget();
    // Behind the plateau's north-west corner: rising up the screen, it crosses the plateau top
    // (in front of it), then the background above.
    const glm::vec3 foot{56.0f, 8.0f, 0.0f};
    addShaft(*engine, foot,
             {.intensity = 0.8f,
              .width = 6.0f,
              .length = 40.0f,
              .slant = 0.0f,
              .noise = 0.0f,
              .bands = 0});
    REQUIRE(engine->step(1));
    const Image& shaft = engine->lastTarget();
    const glm::ivec2 onPlateau = pixelOf(foot) - glm::ivec2(0, 6);
    const glm::ivec2 above = pixelOf(foot) - glm::ivec2(0, 22);
    CHECK(shaft.at(onPlateau.x, onPlateau.y) == plain.at(onPlateau.x, onPlateau.y));
    CHECK(luma(shaft.at(above.x, above.y)) > luma(plain.at(above.x, above.y)));
}

TEST_CASE("golden: backdrop layers fill the background with parallax and leave the scene") {
    auto engine = litScene(15.0f);
    REQUIRE(engine->step(1));
    const Image plain = engine->lastTarget();
    addBackdrops(*engine);
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const Image framed = engine->lastTarget();
    const auto golden =
        obskur::test::checkGolden("backdrop", framed, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    // The background changed; the scene did not.
    CHECK(framed.at(2, 2) != plain.at(2, 2));
    int scene = 0;
    int changed = 0;
    const glm::u8vec4 background = plain.at(2, 2);
    for (int y = 0; y < plain.height; ++y) {
        for (int x = 0; x < plain.width; ++x) {
            if (plain.at(x, y) == background) continue;
            ++scene;
            changed += framed.at(x, y) != plain.at(x, y) ? 1 : 0;
        }
    }
    CHECK(scene > 1000);
    CHECK(changed == 0);
    // The near layer's hills (order 1) cover the far sky; above them the sky shows through.
    const glm::u8vec4 hill{30, 45, 40, 255};
    CHECK(framed.at(2, 30 + 23) == hill);
    CHECK(framed.at(2, 31) != hill);

    // Moving the camera 8 pixels right moves the far layer 2 and the hills 4 pixels left.
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft + glm::vec2(8, 0));
    REQUIRE(engine->step(1));
    const Image& moved = engine->lastTarget();
    CHECK(moved.at(10, 30 + 23) == hill);
    int hillsMatch = 0;
    int skyMatch = 0;
    for (int x = 4; x < 40; ++x) {
        hillsMatch += (moved.at(x - 4, 40) == hill) == (framed.at(x, 40) == hill) ? 1 : 0;
        skyMatch += moved.at(x - 2, 1) == framed.at(x, 1) ? 1 : 0;
    }
    CHECK(hillsMatch == 36);
    CHECK(skyMatch == 36);
}

TEST_CASE("backdrops and shafts are reflected components, the backdrop's image an asset") {
    const obskur::scene::Scene scene; // registers the engine's components
    const entt::meta_type shaft = obskur::scene::findComponent("LightShaft");
    const entt::meta_type backdrop = obskur::scene::findComponent("Backdrop");
    REQUIRE(shaft);
    REQUIRE(backdrop);
    CHECK(obskur::scene::fieldNames(shaft).size() == 9);
    CHECK(obskur::scene::fieldNames(backdrop).size() == 9);
    CHECK(obskur::scene::isAssetField(backdrop, "image"));
}
