// Palette mode (roadmap M7.1, ARCHITECTURE.md §9.11): the OKLab nearest-colour LUT built on the
// GPU matches the CPU maths, every output pixel is a palette colour (invariant 4, palette
// closure), and the dither is anchored to the world.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "core/color.hpp"
#include "gfx/debug.hpp"
#include "render/gbuffer.hpp"
#include "render/palette.hpp"
#include "sim/assets/palette.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>
#include <memory>

namespace {

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

obskur::assets::Palette devartPalette(obskur::Engine& engine) {
    REQUIRE(engine.assets().vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "assets"));
    const auto text = engine.assets().vfs().readText("devart/palette.hex");
    REQUIRE(text.has_value());
    std::string error;
    const auto palette = obskur::assets::parseHexPalette(*text, &error);
    REQUIRE_MESSAGE(palette.has_value(), error);
    return *palette;
}

glm::vec3 oklab(glm::vec3 srgb) {
    return obskur::color::linearToOklab(obskur::color::srgbDecode(srgb));
}

float distance2(glm::vec3 a, glm::vec3 b) {
    const glm::vec3 d = a - b;
    return d.x * d.x + d.y * d.y + d.z * d.z;
}

// The lit scene in the afternoon with a point light and banded light: gradients everywhere.
std::unique_ptr<obskur::Engine> litScene() {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    obskur::gfx::resetDebugCounters();
    obskur::test::lit::build(*engine);
    obskur::scene::Environment& env = engine->scene().environment();
    env.lit = true;
    env.timeOfDay = 16.0f;
    env.lightBands = 6;
    auto& scene = engine->scene();
    const entt::entity light = scene.spawn({88.0f, 72.0f, 16.0f});
    scene.registry().emplace<obskur::scene::Light>(
        light,
        obskur::scene::Light{.color = {255, 170, 90, 255}, .intensity = 2.0f, .radius = 64.0f});
    return engine;
}

} // namespace

TEST_CASE("the palette LUT holds each colour's nearest palette colour in OKLab") {
    auto engine = obskur::test::makeRenderEngine(kSky);
    const obskur::assets::Palette palette = devartPalette(*engine);
    std::string error;
    auto lut = obskur::render::PaletteLut::create(&error);
    REQUIRE_MESSAGE(lut, error);
    lut->build(palette);
    CHECK(obskur::gfx::debugCounters().errors == 0);
    int checked = 0;
    for (int z = 0; z < obskur::render::kPaletteLutSize; z += 7) {
        const obskur::assets::Image slice = lut->texture().readSlice(z);
        REQUIRE(slice.width == obskur::render::kPaletteLutSize);
        for (int y = 0; y < slice.height; ++y) {
            for (int x = 0; x < slice.width; ++x) {
                const glm::u8vec4 got = slice.at(x, y);
                REQUIRE(palette.contains(got));
                const glm::vec3 cell = oklab(glm::vec3(x, y, z) / 63.0f);
                float best = 1e30f;
                for (const glm::u8vec3 c : palette.colors) {
                    best = std::min(best, distance2(oklab(glm::vec3(c) / 255.0f), cell));
                }
                // The GPU's choice is the nearest, up to float differences on near-ties.
                CHECK(distance2(oklab(glm::vec3(got) / 255.0f), cell) <= best + 1e-5f);
                ++checked;
            }
        }
    }
    CHECK(checked == 10 * 64 * 64);
    // A palette colour on the LUT grid maps to itself.
    obskur::assets::Palette grid;
    grid.colors = {{0, 0, 0}, {255, 255, 255}, {255, 0, 0}, {0, 0, 255}};
    lut->build(grid);
    CHECK(lut->texture().readSlice(0).at(0, 0) == glm::u8vec4(0, 0, 0, 255));
    CHECK(lut->texture().readSlice(63).at(63, 63) == glm::u8vec4(255, 255, 255, 255));
    CHECK(lut->texture().readSlice(0).at(63, 0) == glm::u8vec4(255, 0, 0, 255));
    CHECK(lut->texture().readSlice(63).at(0, 0) == glm::u8vec4(0, 0, 255, 255));
}

TEST_CASE("golden: palette closure, every output pixel is a palette colour") {
    for (const float dither : {0.0f, obskur::Engine::kDefaultPaletteDither}) {
        CAPTURE(dither);
        auto engine = litScene();
        const obskur::assets::Palette palette = devartPalette(*engine);
        REQUIRE(engine->setPalette(palette, dither));
        REQUIRE(engine->palette() != nullptr);
        REQUIRE(engine->step(1));
        CHECK(obskur::gfx::debugCounters().errors == 0);
        const obskur::assets::Image& frame = engine->lastTarget();
        int outside = 0;
        for (int y = 0; y < frame.height; ++y) {
            for (int x = 0; x < frame.width; ++x)
                outside += palette.contains(frame.at(x, y)) ? 0 : 1;
        }
        CHECK(outside == 0);
        if (dither > 0.0f) {
            const auto golden = obskur::test::checkGolden("palette_devart", frame, 0,
                                                          obskur::test::defaultGoldenConfig());
            CHECK_MESSAGE(golden.passed, golden.message);
        }
    }
}

TEST_CASE("palette closure holds with bloom, fog and shafts on (M7.6)") {
    auto engine = litScene();
    obskur::scene::Environment& env = engine->scene().environment();
    env.timeOfDay = 21.0f; // dusk: the lantern glows
    env.moonIntensity = 0.3f;
    env.bloomIntensity = 2.0f;
    env.fogDensity = 0.1f;
    env.cloudCover = 0.4f;
    const obskur::assets::Palette palette = devartPalette(*engine);
    REQUIRE(engine->setPalette(palette));
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const obskur::assets::Image& frame = engine->lastTarget();
    int outside = 0;
    for (int y = 0; y < frame.height; ++y) {
        for (int x = 0; x < frame.width; ++x) outside += palette.contains(frame.at(x, y)) ? 0 : 1;
    }
    CHECK(outside == 0);
}

TEST_CASE(
    "palette dithering is anchored to the world, and clearing the palette restores the frame") {
    auto engine = litScene();
    const obskur::assets::Palette palette = devartPalette(*engine);
    const obskur::assets::Image plain = [&] {
        REQUIRE(engine->step(1));
        return engine->lastTarget();
    }();
    REQUIRE(engine->setPalette(palette));
    REQUIRE(engine->step(1));
    const obskur::assets::Image first = engine->lastTarget();
    // The camera 8 pixels further east (a multiple of the 4 × 4 Bayer tile): the overlapping
    // world pixels come out the same.
    obskur::test::setCameraTopLeft(*engine,
                                   obskur::test::lit::kCameraTopLeft + glm::vec2(8.0f, 0.0f));
    REQUIRE(engine->step(1));
    const obskur::assets::Image& second = engine->lastTarget();
    int differ = 0;
    for (int y = 0; y < first.height; ++y) {
        for (int x = 0; x + 8 < first.width; ++x)
            differ += first.at(x + 8, y) == second.at(x, y) ? 0 : 1;
    }
    CHECK(differ == 0);
    // Off again: the frame is the unpaletted one.
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    engine->clearPalette();
    CHECK(engine->palette() == nullptr);
    REQUIRE(engine->step(1));
    CHECK(engine->lastTarget() == plain);
    CHECK(obskur::gfx::debugCounters().errors == 0);
}

TEST_CASE("the debug views bypass the palette, and bad palette files are refused") {
    auto engine = litScene();
    const obskur::assets::Palette palette = devartPalette(*engine);
    REQUIRE(engine->setPalette(palette));
    engine->setDebugView(obskur::render::DebugView::Normals);
    REQUIRE(engine->step(1));
    const obskur::assets::Image normals = engine->gbuffer().read(1);
    const obskur::assets::Image& frame = engine->lastTarget();
    int differ = 0;
    for (int y = 0; y < frame.height; ++y) {
        for (int x = 0; x < frame.width; ++x) {
            differ += glm::u8vec3(frame.at(x, y)) == glm::u8vec3(normals.at(x, y)) ? 0 : 1;
        }
    }
    CHECK(differ == 0);
    std::string error;
    CHECK(!engine->loadPalette("devart/missing.hex", 24.0f, &error));
    CHECK(error == "devart/missing.hex: not found");
    CHECK(!engine->loadPalette("devart/palette.png", 24.0f, &error));
    CHECK(engine->loadPalette("devart/palette.hex", 24.0f, &error));
    CHECK(!engine->setPalette(obskur::assets::Palette{}));
}
