// Height fog and cloud shadows (roadmap M7.4, ARCHITECTURE.md §9.10): fog lies in the low
// ground and leaves the plateau clear; cloud shadows darken patches of sunlit ground; both
// drift with the wind as the simulation runs, and neither touches an unlit scene.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "core/projection.hpp"
#include "gfx/debug.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <memory>

namespace {

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

std::unique_ptr<obskur::Engine> atmosphereScene() {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    obskur::gfx::resetDebugCounters();
    obskur::test::lit::build(*engine);
    obskur::scene::Environment& env = engine->scene().environment();
    env.lit = true;
    env.timeOfDay = 15.0f;
    env.lightBands = 6;
    env.windX = 6.0f;
    env.windY = 3.0f;
    return engine;
}

void fog(obskur::scene::Environment& env) {
    env.fogDensity = 0.15f;
    env.fogHeight = 10.0f; // the low ground (z 0) lies in it, the plateau (z 16) above
    env.fogMax = 0.7f;
    env.fogNoise = 0.8f;
    env.fogNoiseScale = 40.0f;
    env.fogBands = 4;
}

void clouds(obskur::scene::Environment& env) {
    env.cloudCover = 0.5f;
    env.cloudStrength = 0.7f;
    env.cloudScale = 64.0f;
}

// The target pixel showing a world point on the ground.
glm::ivec2 pixelOf(glm::vec3 p) {
    return glm::ivec2(glm::floor(obskur::project(p) - obskur::test::lit::kCameraTopLeft));
}

int luma(glm::u8vec4 c) {
    return 2 * c.r + 5 * c.g + c.b;
}

int differing(const obskur::assets::Image& a, const obskur::assets::Image& b) {
    int n = 0;
    for (int y = 0; y < a.height; ++y) {
        for (int x = 0; x < a.width; ++x) n += a.at(x, y) != b.at(x, y) ? 1 : 0;
    }
    return n;
}

} // namespace

TEST_CASE("golden: height fog fills the low ground and leaves the plateau clear") {
    auto engine = atmosphereScene();
    REQUIRE(engine->step(1));
    const obskur::assets::Image clear = engine->lastTarget();
    fog(engine->scene().environment());
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const obskur::assets::Image& foggy = engine->lastTarget();
    const auto golden =
        obskur::test::checkGolden("fog", foggy, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    // The plateau top (z 16) stands above the fog; the low ground at z 0 lies in it.
    const glm::ivec2 plateau = pixelOf({56.0f, 40.0f, 16.0f});
    CHECK(foggy.at(plateau.x, plateau.y) == clear.at(plateau.x, plateau.y));
    int fogged = 0;
    int low = 0;
    for (int cy = 5; cy < 8; ++cy) {
        for (int cx = 0; cx < 2; ++cx) {
            const glm::ivec2 p =
                pixelOf({float(cx) * 16.0f + 8.0f, float(cy) * 16.0f + 8.0f, 0.0f});
            if (p.x < 0 || p.y < 0 || p.x >= foggy.width || p.y >= foggy.height) continue;
            ++low;
            fogged += foggy.at(p.x, p.y) != clear.at(p.x, p.y) ? 1 : 0;
        }
    }
    CHECK(low > 0);
    CHECK(fogged * 2 >= low); // the noise leaves some gaps, but most of it is fogged
    // The background is never fogged.
    CHECK(foggy.at(0, 0) == clear.at(0, 0));
}

TEST_CASE("golden: cloud shadows darken patches of sunlit ground") {
    auto engine = atmosphereScene();
    REQUIRE(engine->step(1));
    const obskur::assets::Image sunny = engine->lastTarget();
    clouds(engine->scene().environment());
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const obskur::assets::Image& cloudy = engine->lastTarget();
    const auto golden =
        obskur::test::checkGolden("clouds", cloudy, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    int darker = 0;
    int brighter = 0;
    int scene = 0; // pixels that are not the background
    const glm::u8vec4 background = sunny.at(0, 0);
    for (int y = 0; y < cloudy.height; ++y) {
        for (int x = 0; x < cloudy.width; ++x) {
            const int d = luma(cloudy.at(x, y)) - luma(sunny.at(x, y));
            darker += d < 0 ? 1 : 0;
            brighter += d > 0 ? 1 : 0;
            scene += sunny.at(x, y) != background ? 1 : 0;
        }
    }
    CHECK(brighter == 0); // clouds only take light away
    CHECK(darker > scene / 5);
    CHECK(darker < scene * 4 / 5); // patches, not an overcast sky
}

TEST_CASE("fog and clouds drift with the wind and stand still without it") {
    auto engine = atmosphereScene();
    obskur::scene::Environment& env = engine->scene().environment();
    fog(env);
    clouds(env);
    REQUIRE(engine->step(1));
    const obskur::assets::Image before = engine->lastTarget();
    REQUIRE(engine->step(120)); // two seconds
    CHECK(differing(before, engine->lastTarget()) > 0);
    env.windX = 0.0f;
    env.windY = 0.0f;
    REQUIRE(engine->step(1));
    const obskur::assets::Image still = engine->lastTarget();
    REQUIRE(engine->step(120));
    CHECK(differing(still, engine->lastTarget()) == 0);
}

TEST_CASE("an unlit scene shows the art as drawn, with fog and clouds set") {
    auto engine = atmosphereScene();
    obskur::scene::Environment& env = engine->scene().environment();
    env.lit = false;
    REQUIRE(engine->step(1));
    const obskur::assets::Image art = engine->lastTarget();
    fog(env);
    clouds(env);
    REQUIRE(engine->step(1));
    CHECK(differing(art, engine->lastTarget()) == 0);
}

TEST_CASE("the fog and cloud settings round-trip through an environment preset") {
    obskur::scene::Environment env;
    fog(env);
    clouds(env);
    const auto back =
        obskur::scene::environmentFromJson(obskur::scene::environmentToJson(env), nullptr);
    REQUIRE(back.has_value());
    CHECK(*back == env);
}

TEST_CASE("quality skips fog without changing the art or environment") {
    auto engine = atmosphereScene();
    REQUIRE(engine->step(1));
    const auto clear = engine->lastTarget();
    fog(engine->scene().environment());
    engine->setQuality({.fog = false});
    REQUIRE(engine->step(1));
    CHECK(engine->lastTarget() == clear);
    CHECK(engine->scene().environment().fogDensity > 0);
    engine->setQuality({});
    REQUIRE(engine->step(1));
    CHECK(engine->lastTarget() != clear);
}
