// The day cycle (roadmap M7.3, ARCHITECTURE.md §9.7): an environment preset with keys over the
// day, loaded from JSON, lights the scene at fixed hours; the moon lights it at night; the
// clock advances with the simulation.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <memory>

namespace {

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

std::unique_ptr<obskur::Engine> cycleScene() {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    obskur::gfx::resetDebugCounters();
    obskur::test::lit::build(*engine);
    REQUIRE(engine->assets().vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" /
                                         "fixtures"));
    std::string error;
    REQUIRE_MESSAGE(engine->loadEnvironment("environment/cycle.json", &error), error);
    return engine;
}

int luma(glm::u8vec4 c) {
    return 2 * c.r + 5 * c.g + c.b;
}

} // namespace

TEST_CASE("golden: the day cycle at dawn, noon, dusk and night") {
    const float hours[] = {7.0f, 12.0f, 18.5f, 23.0f};
    const char* const names[] = {"cycle_07", "cycle_12", "cycle_18", "cycle_23"};
    int ground[4] = {};
    for (int i = 0; i < 4; ++i) {
        CAPTURE(hours[i]);
        auto engine = cycleScene();
        const obskur::scene::Environment& env = engine->scene().environment();
        REQUIRE(env.lit);
        REQUIRE(env.cycle.size() == 4);
        engine->scene().environment().timeOfDay = hours[i];
        REQUIRE(engine->step(1));
        CHECK(obskur::gfx::debugCounters().errors == 0);
        const auto golden = obskur::test::checkGolden(names[i], engine->lastTarget(), 0,
                                                      obskur::test::defaultGoldenConfig());
        CHECK_MESSAGE(golden.passed, golden.message);
        const glm::ivec2 c{engine->lastTarget().width / 2, engine->lastTarget().height / 2};
        ground[i] = luma(engine->lastTarget().at(c.x - 40, c.y + 20));
    }
    // Noon is the brightest, night the darkest, but the moon still lights it.
    CHECK(ground[1] > ground[0]);
    CHECK(ground[1] > ground[2]);
    CHECK(ground[3] < ground[0]);
    CHECK(ground[3] > 0);
}

TEST_CASE("the moon lights the ground at night only when there is one") {
    auto engine = cycleScene();
    obskur::scene::Environment& env = engine->scene().environment();
    env.timeOfDay = 0.0f;
    REQUIRE(engine->step(1));
    const obskur::assets::Image moonlit = engine->lastTarget();
    env.cycle.clear();
    env.moonIntensity = 0.0f;
    REQUIRE(engine->step(1));
    const glm::ivec2 c{moonlit.width / 2, moonlit.height / 2};
    CHECK(luma(engine->lastTarget().at(c.x - 40, c.y + 20)) < luma(moonlit.at(c.x - 40, c.y + 20)));
}

TEST_CASE("the clock advances with the simulation") {
    auto engine = cycleScene();
    obskur::scene::Environment& env = engine->scene().environment();
    env.timeOfDay = 23.9f;
    env.dayMinutes = 1.0f; // a day per real minute: 0.4 h per second
    REQUIRE(engine->step(60));
    CHECK(env.timeOfDay == doctest::Approx(0.3f).epsilon(1e-3));
    // The keys follow: at 0.3 h the ambient is just past midnight's.
    CHECK(env.ambient == doctest::Approx(0.25f + 0.1f * 0.3f / 6.0f).epsilon(1e-3));
}

TEST_CASE("bad environment presets are refused with the reason") {
    auto engine = cycleScene();
    std::string error;
    CHECK(!engine->loadEnvironment("environment/missing.json", &error));
    CHECK(error == "environment/missing.json: not found");
}
