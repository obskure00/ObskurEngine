#include "render_fixture.hpp"
#include "support/golden.hpp"

#include <doctest/doctest.h>

namespace {

using obskur::DebugRect;
using obskur::test::checkGolden;
using obskur::test::defaultGoldenConfig;
using obskur::test::kFrameHeight;
using obskur::test::kFrameWidth;
using obskur::test::makeRenderEngine;

// Colours with exact 8-bit values (n / 255), so every GPU converts them the same way.
constexpr glm::vec4 kDuskViolet{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::vec4 kAmber{230.0f / 255, 168.0f / 255, 46.0f / 255, 1.0f};

void requireGolden(const char* name, const obskur::assets::Image& frame, int tolerance) {
    const auto result = checkGolden(name, frame, tolerance, defaultGoldenConfig());
    if (result.passed && !result.message.empty()) MESSAGE(result.message); // update mode
    CHECK_MESSAGE(result.passed, result.message);
}

} // namespace

TEST_CASE("golden: clear colour and one solid rectangle") {
    auto engine = makeRenderEngine(kDuskViolet);
    REQUIRE(engine->framebufferSize() == glm::ivec2(kFrameWidth, kFrameHeight));
    engine->debugRects().push_back({.pos = {40, 30}, .size = {96, 64}, .color = kAmber});

    REQUIRE(engine->step(1));
    // Goldens read the low-resolution target, before the upscale (roadmap M1.2).
    requireGolden("clear_and_rect", engine->lastTarget(), 1);
}

TEST_CASE("Engine::step(n) renders the state after exactly n fixed steps") {
    // The rectangle moves one pixel right per fixed step, so its position encodes n.
    const auto render = [](int steps) {
        auto engine = makeRenderEngine(kDuskViolet);
        engine->debugRects().push_back({.pos = {10, 70}, .size = {20, 20}, .color = kAmber});
        engine->setFixedUpdateHook([e = engine.get()](double) { ++e->debugRects()[0].pos.x; });
        REQUIRE(engine->step(steps));
        CHECK(engine->loop().stepCount() == static_cast<std::uint64_t>(steps));
        return engine->lastTarget();
    };

    const obskur::assets::Image a = render(60);
    const obskur::assets::Image b = render(60);
    CHECK_MESSAGE(a == b, "two runs of step(60) gave different frames");

    // After 60 steps the rectangle covers x = 70..89.
    const glm::u8vec4 background = a.at(69, 80);
    const glm::u8vec4 rect = a.at(70, 80);
    CHECK(background != rect);
    CHECK(a.at(89, 80) == rect);
    CHECK(a.at(90, 80) == background);
}
