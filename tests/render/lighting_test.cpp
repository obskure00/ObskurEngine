// The deferred pipeline (roadmap M5.1, ARCHITECTURE.md §9.5, §9.6, §9.11): the frame as a list of
// named passes, the G-buffer, and the linear-space composite. At neutral light every 8-bit code
// survives the sRGB decode, the RGBA16F light and composite targets and the encode unchanged.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "render/gbuffer.hpp"
#include "render/pipeline.hpp"
#include "render/quad.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/light.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

namespace {

using obskur::assets::Image;
using obskur::render::FunctionPass;
using obskur::render::Pipeline;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kSky8{28, 23, 41, 255};

// 128 × 96 opaque texels whose channels run through every 8-bit code (each channel's sequence
// is a permutation step coprime with 256), with a transparent corner.
Image allCodes() {
    Image image(128, 96);
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            const int i = y * image.width + x;
            const bool hole = x + y < 6;
            image.set(x, y,
                      {static_cast<std::uint8_t>(i % 256),
                       static_cast<std::uint8_t>((i * 37 + 11) % 256),
                       static_cast<std::uint8_t>((i * 101 + 7) % 256),
                       static_cast<std::uint8_t>(hole ? 0 : 255)});
        }
    }
    return image;
}

double decode(int code) {
    const double c = code / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

int encode(double l) {
    l = std::clamp(l, 0.0, 1.0);
    const double c = l <= 0.0031308 ? l * 12.92 : 1.055 * std::pow(l, 1.0 / 2.4) - 0.055;
    return static_cast<int>(std::floor(c * 255.0 + 0.5));
}

std::unique_ptr<FunctionPass> pass(std::string name, std::vector<std::string> in,
                                   std::vector<std::string> out, std::vector<std::string>* log) {
    const std::string n = name;
    return std::make_unique<FunctionPass>(std::move(name), std::move(in), std::move(out),
                                          [log, n] { log->push_back(n); });
}

} // namespace

TEST_CASE("pipeline: passes run in order, by name, and inputs must be written first") {
    std::vector<std::string> ran;
    Pipeline p;
    p.setExternal({"Window"});
    p.add(pass("gbuffer", {}, {"A", "Depth"}, &ran));
    p.add(pass("composite", {"A", "L"}, {"C"}, &ran));
    CHECK(p.validate() == "composite reads L, which no earlier pass writes");
    CHECK(p.execute() == p.validate());
    CHECK(ran.empty()); // nothing runs from an inconsistent list

    p.insertBefore("composite", pass("lighting", {"A", "Depth"}, {"L"}, &ran));
    p.insertAfter("composite", pass("upscale", {"C", "Window"}, {"Window"}, &ran));
    CHECK(p.validate().empty());
    CHECK(p.execute().empty());
    CHECK(ran == std::vector<std::string>{"gbuffer", "lighting", "composite", "upscale"});

    // A game adds a pass before another, disables one, replaces one.
    ran.clear();
    p.insertBefore("upscale", pass("heat haze", {"C"}, {"C"}, &ran));
    REQUIRE(p.setEnabled("heat haze", false));
    REQUIRE(p.replace("lighting", pass("my lighting", {"A"}, {"L"}, &ran)));
    CHECK(p.execute().empty());
    CHECK(ran == std::vector<std::string>{"gbuffer", "my lighting", "composite", "upscale"});
    CHECK(p.find("lighting") == nullptr);
    CHECK_FALSE(p.setEnabled("lighting", true));

    // Disabling the pass that writes L leaves composite without its input.
    REQUIRE(p.setEnabled("my lighting", false));
    CHECK(p.validate() == "composite reads L, which no earlier pass writes");
    CHECK(p.remove("my lighting"));
    CHECK(p.passes().size() == 4);
}

TEST_CASE("golden: neutral light reproduces every 8-bit code of the source art exactly") {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::gfx::resetDebugCounters();
    const Image art = allCodes();
    const auto region = engine->atlas().add(art);
    REQUIRE(region.has_value());
    const glm::ivec2 at{40, 30};
    engine->debugSprites().push_back({.pos = at, .region = *region});
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);

    // Bit-exact against the source texels, and the background against the clear colour.
    Image expected(obskur::test::kFrameWidth, obskur::test::kFrameHeight, kSky8);
    for (int y = 0; y < art.height; ++y) {
        for (int x = 0; x < art.width; ++x) {
            const glm::u8vec4 t = art.at(x, y);
            if (obskur::assets::isOpaque(t)) expected.set(at.x + x, at.y + y, t);
        }
    }
    const auto diff = obskur::test::compareImages(engine->lastTarget(), expected, 0);
    CHECK_MESSAGE(diff.matches(), obskur::test::describe(diff, engine->lastTarget(), expected, 0));
    const auto golden = obskur::test::checkGolden("neutral_identity", engine->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);

    // The passes, in order.
    std::vector<std::string> names;
    for (const auto& p : engine->pipeline().passes()) names.push_back(p->name());
    CHECK(names == std::vector<std::string>{"gbuffer", "heightfield", "shadows", "lighting",
                                            "light sprites", "composite", "reflections",
                                            "translucent", "atmosphere", "bloom", "debug view",
                                            "resolve"});
}

TEST_CASE("composite: a replaced lighting pass multiplies linear albedo, then encodes") {
    auto engine = obskur::test::makeRenderEngine(kSky);
    const Image art = allCodes();
    const auto region = engine->atlas().add(art);
    REQUIRE(region.has_value());
    engine->debugSprites().push_back({.pos = {40, 30}, .region = *region});
    const glm::vec3 light{0.5f, 1.0f, 0.25f};
    obskur::render::GBuffer& g = engine->gbuffer();
    REQUIRE(engine->pipeline().replace(
        "lighting", std::make_unique<FunctionPass>("dim lighting", std::vector<std::string>{"A"},
                                                   std::vector<std::string>{"L"},
                                                   [&g, light] { g.fillLight(light); })));
    REQUIRE(engine->step(1));

    int worst = 0;
    for (int y = 0; y < art.height; ++y) {
        for (int x = 0; x < art.width; ++x) {
            const glm::u8vec4 t = art.at(x, y);
            if (!obskur::assets::isOpaque(t)) continue;
            const glm::u8vec4 got = engine->lastTarget().at(40 + x, 30 + y);
            for (int c = 0; c < 3; ++c) {
                const int want = encode(decode(t[c]) * double(light[c]));
                worst = std::max(worst, std::abs(int(got[c]) - want));
            }
            CHECK(got.a == 255);
        }
    }
    CHECK(worst <= 1); // half-float light and composite: at most one code off
    // The sky is lit too: it is albedo in A.
    const glm::u8vec4 sky = engine->lastTarget().at(1, 1);
    CHECK(std::abs(int(sky.r) - encode(decode(kSky8.r) * 0.5)) <= 1);
    CHECK(sky.g == kSky8.g);
}

TEST_CASE("golden: hemisphere ambient and the sun in the morning, at noon and in the evening") {
    const float hours[] = {8.0f, 12.0f, 17.0f};
    const char* const names[] = {"lit_sun_08", "lit_sun_12", "lit_sun_17"};
    int southMinusEast[3] = {};
    for (int i = 0; i < 3; ++i) {
        CAPTURE(hours[i]);
        auto engine = obskur::test::makeRenderEngine(kSky);
        obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
        obskur::gfx::resetDebugCounters();
        obskur::test::lit::build(*engine);
        obskur::scene::Environment& env = engine->scene().environment();
        env.lit = true;
        env.timeOfDay = hours[i];
        REQUIRE(engine->step(1));
        CHECK(obskur::gfx::debugCounters().errors == 0);
        const auto golden = obskur::test::checkGolden(names[i], engine->lastTarget(), 0,
                                                      obskur::test::defaultGoldenConfig());
        CHECK_MESSAGE(golden.passed, golden.message);

        const glm::ivec2 origin = engine->cameraView().origin;
        const auto at = [&](glm::vec3 world) {
            const glm::vec2 s = obskur::project(world);
            return engine->lastTarget().at(int(std::floor(s.x)) - origin.x,
                                           int(std::floor(s.y)) - origin.y);
        };
        // The background is unlit: exactly the clear colour.
        CHECK(engine->lastTarget().at(0, 0) == kSky8);
        // The plateau's faces: south at y = 64, east at x = 96. The ramp (x 48–64) shadows the
        // south probe in the evening (§9.8), so the faces' orientation is checked without
        // terrain shadows.
        env.terrainShadows = false;
        REQUIRE(engine->step(1));
        const auto luma = [](glm::u8vec4 c) { return 2 * c.r + 5 * c.g + c.b; };
        southMinusEast[i] = luma(at({64.0f, 64.0f, 8.0f})) - luma(at({96.0f, 40.0f, 8.0f}));
    }
    // The morning sun lights the east face more than the south; the noon sun the south face;
    // the evening sun is in the west, away from the east face.
    CHECK(southMinusEast[0] < 0);
    CHECK(southMinusEast[1] > 0);
    CHECK(southMinusEast[2] > 0);
}

TEST_CASE("golden: a point light at several heights over the scene at night") {
    const float heights[] = {4.0f, 16.0f, 40.0f};
    const char* const names[] = {"lit_point_04", "lit_point_16", "lit_point_40"};
    int under[3] = {};
    for (int i = 0; i < 3; ++i) {
        CAPTURE(heights[i]);
        auto engine = obskur::test::makeRenderEngine(kSky);
        obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
        obskur::gfx::resetDebugCounters();
        obskur::test::lit::build(*engine);
        obskur::scene::Environment& env = engine->scene().environment();
        env.lit = true;
        env.timeOfDay = 0.0f; // night: no sun
        env.ambient = 0.15f;
        auto& scene = engine->scene();
        const entt::entity light = scene.spawn({88.0f, 72.0f, heights[i]});
        scene.registry().emplace<obskur::scene::Light>(
            light, obskur::scene::Light{
                       .color = {255, 200, 140, 255}, .intensity = 2.0f, .radius = 80.0f});
        // A spot light off to the side and one far off screen (culled).
        const entt::entity spot = scene.spawn({24.0f, 40.0f, 40.0f});
        scene.registry().emplace<obskur::scene::Light>(
            spot, obskur::scene::Light{.kind = obskur::scene::LightKind::Spot,
                                       .color = {140, 180, 255, 255},
                                       .intensity = 3.0f,
                                       .radius = 72.0f,
                                       .direction = {0.0f, 0.3f, -1.0f},
                                       .coneDegrees = 25.0f});
        const entt::entity far = scene.spawn({2000.0f, 0.0f, 0.0f});
        scene.registry().emplace<obskur::scene::Light>(far);
        REQUIRE(engine->step(1));
        CHECK(obskur::gfx::debugCounters().errors == 0);
        CHECK(engine->renderStats().lights == 2);
        const auto golden = obskur::test::checkGolden(names[i], engine->lastTarget(), 0,
                                                      obskur::test::defaultGoldenConfig());
        CHECK_MESSAGE(golden.passed, golden.message);
        CHECK(engine->lastTarget().at(0, 0) == kSky8);
        const glm::ivec2 origin = engine->cameraView().origin;
        const glm::vec2 s = obskur::project({88.0f, 72.0f, 0.0f});
        const glm::u8vec4 c = engine->lastTarget().at(int(s.x) - origin.x, int(s.y) - origin.y);
        under[i] = 2 * c.r + 5 * c.g + c.b;
    }
    // The ground under the light is brightest when the light hangs low.
    CHECK(under[0] > under[1]);
    CHECK(under[1] > under[2]);
}

namespace {

// The night scene of the point-light goldens with a light at 16, banded into `bands`.
std::unique_ptr<obskur::Engine> bandedNight(int bands, glm::vec2 cameraTopLeft) {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, cameraTopLeft);
    obskur::test::lit::build(*engine);
    obskur::scene::Environment& env = engine->scene().environment();
    env.lit = true;
    env.timeOfDay = 0.0f;
    env.ambient = 0.15f;
    env.lightBands = bands;
    auto& scene = engine->scene();
    const entt::entity light = scene.spawn({88.0f, 72.0f, 16.0f});
    scene.registry().emplace<obskur::scene::Light>(
        light,
        obskur::scene::Light{.color = {255, 200, 140, 255}, .intensity = 2.0f, .radius = 80.0f});
    return engine;
}

} // namespace

TEST_CASE("golden: light banded into 4 and 8 bands with a world-anchored dither") {
    const int bands[] = {4, 8};
    const char* const names[] = {"lit_banded_4", "lit_banded_8"};
    for (int i = 0; i < 2; ++i) {
        CAPTURE(bands[i]);
        obskur::gfx::resetDebugCounters();
        auto engine = bandedNight(bands[i], obskur::test::lit::kCameraTopLeft);
        REQUIRE(engine->step(1));
        CHECK(obskur::gfx::debugCounters().errors == 0);
        const auto golden = obskur::test::checkGolden(names[i], engine->lastTarget(), 0,
                                                      obskur::test::defaultGoldenConfig());
        CHECK_MESSAGE(golden.passed, golden.message);
        CHECK(engine->lastTarget().at(0, 0) == kSky8); // unlit: never banded
    }

    // Banding takes smooth light to a few levels: a uniform grey floor under a point light,
    // without dither, shows at most one colour per band it spans.
    const auto colours = [](int b) {
        auto engine = obskur::test::makeRenderEngine(kSky);
        obskur::test::setCameraTopLeft(*engine, {-100.0f, 0.0f});
        const auto floor = engine->atlas().add(Image(200, 120, {128, 128, 128, 255}));
        REQUIRE(floor.has_value());
        engine->debugSprites().push_back(obskur::flatSprite({-100, 0}, 0.0f, *floor));
        obskur::scene::Environment& env = engine->scene().environment();
        env.lit = true;
        env.timeOfDay = 0.0f;
        env.ambient = 0.0f;
        env.lightBands = b;
        env.bandDither = 0.0f;
        const entt::entity light = engine->scene().spawn({60.0f, 60.0f, 24.0f});
        engine->scene().registry().emplace<obskur::scene::Light>(
            light, obskur::scene::Light{.color = {255, 255, 255, 255}, .radius = 90.0f});
        REQUIRE(engine->step(1));
        std::vector<std::uint32_t> seen;
        const Image& frame = engine->lastTarget();
        for (int y = 0; y < 120; ++y) {
            for (int x = 0; x < 200; ++x) {
                const std::uint32_t key = obskur::render::packTint(frame.at(x, y));
                if (std::find(seen.begin(), seen.end(), key) == seen.end()) seen.push_back(key);
            }
        }
        return seen.size();
    };
    CHECK(colours(0) > 20);
    CHECK(colours(4) <= 6); // bands 0..4 and the sky
}

TEST_CASE("light banding: the dither stays on the world while the camera scrolls") {
    // Two frames a few pixels apart: where they overlap, every pixel matches, so the Bayer
    // pattern moves with the world and does not crawl.
    const glm::vec2 a = obskur::test::lit::kCameraTopLeft;
    const glm::ivec2 shifts[] = {{3, 0}, {0, 5}, {-7, 2}, {1, 1}};
    auto first = bandedNight(4, a);
    REQUIRE(first->step(1));
    const Image one = first->lastTarget();
    for (const glm::ivec2 d : shifts) {
        CAPTURE(d);
        auto second = bandedNight(4, a + glm::vec2(d));
        REQUIRE(second->step(1));
        const Image& two = second->lastTarget();
        const glm::ivec2 shift = second->cameraView().origin - first->cameraView().origin;
        REQUIRE(shift == d);
        int differ = 0;
        for (int y = 0; y < two.height; ++y) {
            for (int x = 0; x < two.width; ++x) {
                const int ox = x + shift.x, oy = y + shift.y;
                if (ox < 0 || oy < 0 || ox >= one.width || oy >= one.height) continue;
                if (two.at(x, y) != one.at(ox, oy)) ++differ;
            }
        }
        CHECK(differ == 0);
    }
}
