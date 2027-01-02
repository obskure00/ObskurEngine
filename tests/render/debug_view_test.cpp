// The render debug panel (roadmap M5.8, ARCHITECTURE.md §9.12, §17 Render): buffer views that
// show the G-buffer's targets exactly, pass toggles that refuse to break the pass list, and GPU
// times per pass.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "render/gbuffer.hpp"
#include "render/quad.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <memory>
#include <string>

namespace {

using obskur::assets::Image;
using obskur::render::DebugView;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kBlack{0, 0, 0, 255};

// The night scene of the point-light goldens, with a light at 16.
std::unique_ptr<obskur::Engine> night(DebugView view) {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    obskur::test::lit::build(*engine);
    obskur::scene::Environment& env = engine->scene().environment();
    env.lit = true;
    env.timeOfDay = 0.0f;
    env.ambient = 0.15f;
    auto& scene = engine->scene();
    const entt::entity light = scene.spawn({88.0f, 72.0f, 16.0f});
    scene.registry().emplace<obskur::scene::Light>(
        light,
        obskur::scene::Light{.color = {255, 200, 140, 255}, .intensity = 2.0f, .radius = 80.0f});
    engine->setDebugView(view);
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    return engine;
}

glm::u8vec4 pixelAt(const obskur::Engine& engine, glm::vec3 world) {
    const glm::ivec2 origin = engine.cameraView().origin;
    const glm::vec2 s = obskur::project(world);
    return engine.lastTarget().at(int(std::floor(s.x)) - origin.x, int(std::floor(s.y)) - origin.y);
}

// Every pixel of the frame against a G-buffer target's RGB (rows top to bottom in both).
int mismatches(const Image& frame, const Image& target) {
    REQUIRE(frame.width == target.width);
    REQUIRE(frame.height == target.height);
    int n = 0;
    for (int y = 0; y < frame.height; ++y) {
        for (int x = 0; x < frame.width; ++x) {
            const glm::u8vec4 a = frame.at(x, y);
            const glm::u8vec4 b = target.at(x, y);
            n += (a.r != b.r || a.g != b.g || a.b != b.b) ? 1 : 0;
        }
    }
    return n;
}

} // namespace

TEST_CASE("buffer views show the G-buffer's albedo, normals and emissive exactly") {
    obskur::gfx::resetDebugCounters();
    const struct {
        DebugView view;
        std::uint32_t target;
    } cases[] = {{DebugView::Albedo, 0}, {DebugView::Normals, 1}, {DebugView::Emissive, 2}};
    for (const auto& c : cases) {
        CAPTURE(obskur::render::debugViewName(c.view));
        const auto engine = night(c.view);
        CHECK(mismatches(engine->lastTarget(), engine->gbuffer().read(c.target)) == 0);
    }
}

TEST_CASE("golden: the nearness, height and light views") {
    obskur::gfx::resetDebugCounters();
    const auto nearness = night(DebugView::Nearness);
    const auto height = night(DebugView::Height);
    const auto light = night(DebugView::Light);
    for (const auto* e : {nearness.get(), height.get()}) {
        CHECK(e->lastTarget().at(0, 0) == kBlack); // the background has no depth
    }
    // Nearer ground is brighter.
    const glm::u8vec4 nearGround = pixelAt(*nearness, {8.0f, 120.0f, 0.0f});
    const glm::u8vec4 farGround = pixelAt(*nearness, {8.0f, 8.0f, 0.0f});
    CHECK(nearGround.r > farGround.r);
    // Both surfaces lie on exact band boundaries. The same floor must stay in
    // the same band at different depths, including across a camera shift.
    const auto floor = pixelAt(*height, {16.0f, 100.0f, 0.0f});
    const auto top = pixelAt(*height, {64.0f, 40.0f, 16.0f});
    CHECK(top != floor);
    CHECK(floor == glm::u8vec4(169, 0, 0, 255));
    CHECK(top == glm::u8vec4(74, 169, 0, 255));
    for (float dy : {0.0f, 5.0f, -7.0f}) {
        obskur::test::setCameraTopLeft(*height,
                                       obskur::test::lit::kCameraTopLeft + glm::vec2(0, dy));
        REQUIRE(height->step(1));
        CHECK(pixelAt(*height, {8.0f, 8.0f, 0.0f}) == floor);
        CHECK(pixelAt(*height, {8.0f, 120.0f, 0.0f}) == floor);
        CHECK(pixelAt(*height, {56.0f, 40.0f, 16.0f}) == top);
        CHECK(pixelAt(*height, {72.0f, 48.0f, 16.0f}) == top);
    }
    obskur::test::setCameraTopLeft(*height, obskur::test::lit::kCameraTopLeft);
    REQUIRE(height->step(1));
    // Light: the unlit background shows neutral light, white.
    CHECK(light->lastTarget().at(0, 0) == glm::u8vec4(255, 255, 255, 255));
    for (const auto& [name, e] : {std::pair{"debug_view_nearness", nearness.get()},
                                  std::pair{"debug_view_height", height.get()},
                                  std::pair{"debug_view_light", light.get()}}) {
        const auto golden = obskur::test::checkGolden(name, e->lastTarget(), 0,
                                                      obskur::test::defaultGoldenConfig());
        CHECK_MESSAGE(golden.passed, golden.message);
    }
}

TEST_CASE("height bands retain fractional surfaces on either side of the boundary") {
    auto engine = obskur::test::makeRenderEngine(kSky);
    const auto patch = engine->atlas().add(Image(12, 12, {128, 128, 128, 255}));
    REQUIRE(patch.has_value());
    int x = 0;
    for (float z : {-0.01f, 0.0f, 7.99f, 8.0f}) {
        engine->debugSprites().push_back(obskur::flatSprite({x, 0}, z, *patch));
        x += 16;
    }
    engine->setDebugView(DebugView::Height);
    REQUIRE(engine->step(1));
    const auto& frame = engine->lastTarget();
    CHECK(frame.at(6, 6) != frame.at(22, 6));
    CHECK(frame.at(22, 6) == frame.at(38, 6));
    CHECK(frame.at(38, 6) != frame.at(54, 6));
}

TEST_CASE("the final view is the frame itself") {
    const auto plain = night(DebugView::Final);
    auto viewed = night(DebugView::Light);
    viewed->setDebugView(DebugView::Final);
    REQUIRE(viewed->step(1));
    CHECK(mismatches(plain->lastTarget(), viewed->lastTarget()) == 0);
}

TEST_CASE("pass toggles keep the pass list valid") {
    auto engine = obskur::test::makeRenderEngine(kSky);
    std::string why;
    CHECK_FALSE(engine->setPassEnabled("lighting", false, &why));
    CHECK(why == "light sprites reads L, which no earlier pass writes");
    CHECK(engine->pipeline().find("lighting")->enabled());
    CHECK_FALSE(engine->setPassEnabled("no such pass", false, &why));
    CHECK(engine->setPassEnabled("translucent", false, &why));
    CHECK_FALSE(engine->pipeline().find("translucent")->enabled());
    CHECK(engine->setPassEnabled("light sprites", false));
    CHECK(engine->setPassEnabled("translucent", true));
    REQUIRE(engine->step(1));
}

TEST_CASE("each pass has a GPU time after a few frames") {
    auto engine = night(DebugView::Final);
    for (int i = 0; i < 4; ++i) REQUIRE(engine->step(1));
    for (const auto& pass : engine->pipeline().passes()) {
        CAPTURE(pass->name());
        CHECK(engine->passMilliseconds(pass->name()) >= 0.0);
    }
    CHECK(engine->passMilliseconds("no such pass") < 0.0);
}
