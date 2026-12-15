// Weather (roadmap M8.4, ARCHITECTURE.md §9.10): rain streaks, snow and falling leaves over the
// lit test scene, and wet ground that darkens and glints under a lamp, at whole pixels and the
// same every run.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "sim/fx/weather.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <memory>

namespace {

using obskur::assets::Image;
using obskur::scene::Environment;

constexpr glm::vec4 kSky{70.0f / 255, 78.0f / 255, 92.0f / 255, 1.0f};

// The lit scene under a grey afternoon sky, with the lamp lit.
std::unique_ptr<obskur::Engine> weatherScene(void (*setup)(Environment&)) {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    obskur::gfx::resetDebugCounters();
    obskur::test::lit::build(*engine);
    Environment& env = engine->scene().environment();
    env.lit = true;
    env.timeOfDay = 16.0f;
    env.sunIntensity = 0.6f;
    env.ambient = 0.6f;
    env.skyColor = {140, 150, 170};
    env.lightBands = 6;
    env.windGust = 0.0f;
    setup(env);
    auto& scene = engine->scene();
    const entt::entity lamp =
        scene.spawn(obskur::test::lit::kLanternFoot + glm::vec3(0.0f, 0.0f, 16.0f));
    scene.registry().emplace<obskur::scene::Light>(
        lamp,
        obskur::scene::Light{.color = {255, 190, 120, 255}, .intensity = 1.5f, .radius = 72.0f});
    return engine;
}

void checkWeatherGolden(const char* name, void (*setup)(Environment&), int steps,
                        std::size_t minParticles) {
    auto engine = weatherScene(setup);
    REQUIRE(engine->step(steps));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    CHECK(engine->renderStats().particles >= minParticles);
    const auto golden = obskur::test::checkGolden(name, engine->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}

// The mean brightness (r + g + b) of the target's pixels in [lo, hi).
double meanBrightness(const Image& image, glm::ivec2 lo, glm::ivec2 hi) {
    double sum = 0.0;
    int n = 0;
    for (int y = lo.y; y < hi.y; ++y) {
        for (int x = lo.x; x < hi.x; ++x) {
            const glm::u8vec4 c = image.at(x, y);
            sum += double(c.r) + double(c.g) + double(c.b);
            ++n;
        }
    }
    return n > 0 ? sum / n : 0.0;
}

} // namespace

TEST_CASE("golden: rain") {
    checkWeatherGolden(
        "weather_rain",
        [](Environment& env) {
            env.rain = 1.0f;
            env.wetness = 1.0f;
            env.windX = 10.0f;
            env.windY = -4.0f;
        },
        60, 60);
}

TEST_CASE("golden: snow") {
    checkWeatherGolden(
        "weather_snow",
        [](Environment& env) {
            env.snow = 1.0f;
            env.weatherHeight = 48.0f; // a shorter fall, so the flakes land within the test
        },
        200, 60);
}

TEST_CASE("golden: falling leaves") {
    checkWeatherGolden(
        "weather_leaves",
        [](Environment& env) {
            env.leaves = 1.0f;
            env.weatherHeight = 48.0f;
            env.windX = 8.0f;
            env.windY = 4.0f;
        },
        240, 10);
}

TEST_CASE("golden: wet ground darkens and glints under the lamp") {
    // One engine at a time: each owns the current GL context.
    const auto frame = [](float wetness) {
        auto engine = weatherScene([](Environment& env) {
            env.timeOfDay = 21.0f; // dusk: the lamp is the light that matters
            env.moonIntensity = 0.3f;
        });
        engine->scene().environment().wetness = wetness;
        REQUIRE(engine->step(2));
        return engine;
    };
    Image dry;
    {
        auto engine = frame(0.0f);
        dry = engine->lastTarget();
    }
    auto wet = frame(1.0f);
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const Image& out = wet->lastTarget();
    // The grass left of the character, out of the lamp's glint, is darker wet.
    const glm::ivec2 lo{40, 100};
    const glm::ivec2 hi{80, 110};
    CHECK(meanBrightness(out, lo, hi) < meanBrightness(dry, lo, hi) * 0.85);
    // Near the lamp some ground pixels are brighter wet: the glint.
    int brighter = 0;
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            const glm::u8vec4 a = out.at(x, y);
            const glm::u8vec4 b = dry.at(x, y);
            brighter += int(a.r) + a.g + a.b > int(b.r) + b.g + b.b + 30 ? 1 : 0;
        }
    }
    CHECK(brighter > 10);
    const auto golden =
        obskur::test::checkGolden("weather_wet", out, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}
