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
#include "sim/scene/environment.hpp"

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
    CHECK(names == std::vector<std::string>{"gbuffer", "lighting", "composite", "resolve"});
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
        // The plateau's faces: south at y = 64, east at x = 96.
        const auto luma = [](glm::u8vec4 c) { return 2 * c.r + 5 * c.g + c.b; };
        southMinusEast[i] = luma(at({64.0f, 64.0f, 8.0f})) - luma(at({96.0f, 40.0f, 8.0f}));
    }
    // The morning sun lights the east face more than the south; the noon sun the south face;
    // the evening sun is in the west, away from the east face.
    CHECK(southMinusEast[0] < 0);
    CHECK(southMinusEast[1] > 0);
    CHECK(southMinusEast[2] > 0);
}
