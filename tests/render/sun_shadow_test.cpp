// Ray-marched shadows (roadmap M6.4, ARCHITECTURE.md §9.8): the sun and opted-in lights march
// through the shadow heightfield, so the plateau and occluders cast shadows with dithered edges.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "render/gbuffer.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/shadow.hpp"

#include "core/projection.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <memory>

namespace {

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

std::unique_ptr<obskur::Engine> litScene(float hour, bool terrainShadows) {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    obskur::gfx::resetDebugCounters();
    obskur::test::lit::build(*engine);
    obskur::scene::Environment& env = engine->scene().environment();
    env.lit = true;
    env.timeOfDay = hour;
    env.terrainShadows = terrainShadows;
    return engine;
}

glm::u8vec4 pixelAt(const obskur::Engine& engine, glm::vec3 world) {
    const glm::ivec2 origin = engine.cameraView().origin;
    const glm::vec2 s = obskur::project(world);
    return engine.lastTarget().at(int(std::floor(s.x)) - origin.x, int(std::floor(s.y)) - origin.y);
}

int luma(glm::u8vec4 c) {
    return 2 * c.r + 5 * c.g + c.b;
}

// A light by the plateau's east side with an invisible wall (a box occluder) south of it.
constexpr glm::vec3 kLamp{112.0f, 24.0f, 6.0f};
constexpr glm::vec3 kBehindWall{112.0f, 52.0f, 0.0f};
constexpr glm::vec3 kBesideLamp{104.0f, 28.0f, 0.0f};

std::unique_ptr<obskur::Engine> lampScene(bool shadows) {
    auto engine = litScene(0.0f, true);
    engine->scene().environment().ambient = 0.15f;
    auto& scene = engine->scene();
    const entt::entity lamp = scene.spawn(kLamp);
    scene.registry().emplace<obskur::scene::Light>(
        lamp,
        obskur::scene::Light{
            .color = {255, 200, 140, 255}, .intensity = 2.0f, .radius = 48.0f, .shadows = shadows});
    const entt::entity wall = scene.spawn({112.0f, 40.0f, 0.0f});
    scene.registry().emplace<obskur::scene::Occluder>(
        wall, obskur::scene::Occluder{.shape = obskur::scene::OccluderShape::Box,
                                      .halfExtents = {8.0f, 2.0f},
                                      .top = 14.0f});
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    return engine;
}

} // namespace

TEST_CASE("golden: the plateau casts the sun's shadow in the morning and the evening") {
    const float hours[] = {8.0f, 17.0f};
    const char* const names[] = {"shadow_sun_08", "shadow_sun_17"};
    // The plateau's centre on screen: in the morning the sun is in the east and the shadow falls
    // west of it (left on screen); in the evening the sun is in the west and it falls east.
    for (int i = 0; i < 2; ++i) {
        CAPTURE(hours[i]);
        const auto withShadows = litScene(hours[i], true);
        REQUIRE(withShadows->step(1));
        CHECK(obskur::gfx::debugCounters().errors == 0);
        const auto golden = obskur::test::checkGolden(names[i], withShadows->lastTarget(), 0,
                                                      obskur::test::defaultGoldenConfig());
        CHECK_MESSAGE(golden.passed, golden.message);
        const auto without = litScene(hours[i], false);
        REQUIRE(without->step(1));
        const obskur::assets::Image& a = withShadows->lastTarget();
        const obskur::assets::Image& b = without->lastTarget();
        const float centre =
            obskur::project({64.0f, 40.0f, 16.0f}).x - float(withShadows->cameraView().origin.x);
        int darker = 0;
        int lighter = 0;
        double sumX = 0.0;
        for (int y = 0; y < a.height; ++y) {
            for (int x = 0; x < a.width; ++x) {
                const int d = luma(a.at(x, y)) - luma(b.at(x, y));
                if (d < 0) {
                    ++darker;
                    sumX += x;
                } else if (d > 0) {
                    ++lighter;
                }
            }
        }
        CHECK(lighter == 0); // shadows only take light away
        REQUIRE(darker > 200);
        const double meanX = sumX / darker;
        if (i == 0) CHECK(meanX < centre);
        if (i == 1) CHECK(meanX > centre);
    }
}

TEST_CASE("no sun shadows at night, while unlit or when they are turned off") {
    for (const bool lit : {true, false}) {
        CAPTURE(lit);
        const auto night = litScene(0.0f, true);
        night->scene().environment().lit = lit;
        REQUIRE(night->step(1));
        const auto plain = litScene(0.0f, false);
        plain->scene().environment().lit = lit;
        REQUIRE(plain->step(1));
        CHECK(night->lastTarget() == plain->lastTarget());
    }
}

TEST_CASE("golden: a light with shadows on is blocked by an occluder; with them off it is not") {
    const auto shadowed = lampScene(true);
    const auto plain = lampScene(false);
    const auto golden = obskur::test::checkGolden("light_shadow_wall", shadowed->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    CHECK(luma(pixelAt(*shadowed, kBehindWall)) < luma(pixelAt(*plain, kBehindWall)));
    CHECK(pixelAt(*shadowed, kBesideLamp) == pixelAt(*plain, kBesideLamp));
}

TEST_CASE("soft shadow sun visibility is world locked and skips unlit or disabled tracing") {
    auto engine = litScene(9.f, true);
    // Tall, separated posts exercise the moving heightfield stamp as well as terrain.
    auto& world = engine->scene();
    for (float height : {10.f, 20.f, 30.f}) {
        auto post = world.spawn({96, 48 + height * 2, 0});
        world.registry().emplace<obskur::scene::Occluder>(
            post, obskur::scene::Occluder{.radius = 3, .top = height});
    }
    REQUIRE(engine->step(1));
    const auto crisp = engine->gbuffer().readShadow();
    engine->setQuality({.softShadows = true});
    REQUIRE(engine->step(1));
    const auto soft = engine->gbuffer().readShadow();
    int partial = 0, crispPartial = 0;
    for (int y = 0; y < soft.height; ++y)
        for (int x = 0; x < soft.width; ++x) {
            auto g = soft.at(x, y).g;
            if (g > 0 && g < 255) ++partial;
            if (crisp.at(x, y).g != 0 && crisp.at(x, y).g != 255) ++crispPartial;
        }
    CHECK(crispPartial == 0);
    REQUIRE(partial > 20);
    const auto origin = engine->cameraView().origin;
    const auto start = engine->camera().position;
    for (int i = 1; i <= 16; ++i) {
        engine->camera().position = start + glm::vec2{float(i) * .5f, float(i) * .25f};
        REQUIRE(engine->step(1));
        const auto delta = engine->cameraView().origin - origin;
        REQUIRE(delta.x == (i + 1) / 2);
        REQUIRE(delta.y == (i + 2) / 4);
        const auto next = engine->gbuffer().readShadow();
        int mismatches = 0;
        for (int y = 0; y < soft.height - delta.y; ++y)
            for (int x = 0; x < soft.width - delta.x; ++x)
                if (soft.at(x + delta.x, y + delta.y).g != next.at(x, y).g) ++mismatches;
        CAPTURE(i);
        CHECK(mismatches == 0);
    }
    auto& env = engine->scene().environment();
    auto clear = [&] {
        REQUIRE(engine->step(1));
        const auto mask = engine->gbuffer().readShadow();
        for (std::size_t i = 1; i < mask.pixels.size(); i += 4)
            if (mask.pixels[i] != 255) FAIL("Unexpected sun shadow at byte " << i);
    };
    env.terrainShadows = false;
    clear();
    env.terrainShadows = true;
    env.lit = false;
    clear();
    env.lit = true;
    env.timeOfDay = 0;
    clear();
    env.timeOfDay = 9;
    engine->setQuality({.shadows = obskur::render::Shadows::Local, .softShadows = true});
    clear();
    CHECK(obskur::gfx::debugCounters().errors == 0);
}
