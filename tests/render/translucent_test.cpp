// The translucent forward pass (roadmap M5.6, ARCHITECTURE.md §9.9): translucent sprites blend
// over the lit, composited colour far to near, tested against the opaque depth without writing
// it, and lit once per instance from the same light buffer as pass 3.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "render/quad.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>

namespace {

using obskur::assets::Image;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kSky8{28, 23, 41, 255};

double decode(int code) {
    const double c = code / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

int encode(double l) {
    l = std::clamp(l, 0.0, 1.0);
    const double c = l <= 0.0031308 ? l * 12.92 : 1.055 * std::pow(l, 1.0 / 2.4) - 0.055;
    return static_cast<int>(std::floor(c * 255.0 + 0.5));
}

// A puff of smoke: three overlapping soft lobes whose alpha falls off in steps of 34 (0 to 170).
Image smoke() {
    Image image(24, 24, {0, 0, 0, 0});
    struct Lobe {
        float x, y, r;
    };
    const Lobe lobes[] = {{8.0f, 14.0f, 7.5f}, {15.5f, 13.0f, 7.5f}, {12.0f, 7.5f, 6.5f}};
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            float a = 0.0f;
            for (const Lobe& l : lobes) {
                const float d = std::hypot(float(x) + 0.5f - l.x, float(y) + 0.5f - l.y);
                a = std::max(a, 1.0f - d / l.r);
            }
            const int step = std::clamp(static_cast<int>(a * 8.0f), 0, 5);
            if (step == 0) continue;
            image.set(x, y, {205, 205, 212, static_cast<std::uint8_t>(step * 34)});
        }
    }
    return image;
}

// A solid square of one colour and alpha.
Image square(glm::u8vec4 colour) {
    return Image(8, 8, colour);
}

// Registers image as a scene sprite image and returns its id.
std::uint32_t addImage(obskur::Engine& engine, const Image& image) {
    const auto region = engine.atlas().add(image);
    REQUIRE(region.has_value());
    engine.spriteImages().push_back(*region);
    return static_cast<std::uint32_t>(engine.spriteImages().size() - 1);
}

entt::entity spawnTranslucent(obskur::Engine& engine, glm::vec3 foot, std::uint32_t image,
                              glm::ivec2 pivot) {
    auto& scene = engine.scene();
    const entt::entity e = scene.spawn(foot);
    scene.registry().emplace<obskur::scene::Sprite>(
        e, obskur::scene::Sprite{.image = image, .pivot = pivot, .translucent = true});
    return e;
}

glm::u8vec4 pixelAt(const obskur::Engine& engine, glm::vec3 world) {
    const glm::ivec2 origin = engine.cameraView().origin;
    const glm::vec2 s = obskur::project(world);
    return engine.lastTarget().at(int(std::floor(s.x)) - origin.x, int(std::floor(s.y)) - origin.y);
}

int luma(glm::u8vec4 c) {
    return 2 * c.r + 5 * c.g + c.b;
}

} // namespace

TEST_CASE("golden: smoke near a point light at night") {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    obskur::gfx::resetDebugCounters();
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
    const std::uint32_t puff = addImage(*engine, smoke());
    // Two puffs by the light, one rising in front of the other; one far from it in the dark; one
    // behind the plateau, whose lower part the plateau hides.
    spawnTranslucent(*engine, {92.0f, 80.0f, 4.0f}, puff, {12, 20});
    spawnTranslucent(*engine, {80.0f, 70.0f, 12.0f}, puff, {12, 20});
    spawnTranslucent(*engine, {12.0f, 120.0f, 2.0f}, puff, {12, 20});
    spawnTranslucent(*engine, {56.0f, 6.0f, 0.0f}, puff, {12, 20});
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    CHECK(engine->renderStats().translucentQuads == 4);
    const auto golden = obskur::test::checkGolden("translucent_smoke", engine->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    CHECK(engine->lastTarget().at(0, 0) == kSky8);
}

TEST_CASE("translucent sprites blend in linear space and are lit per instance") {
    // Over the unlit background, so only the sprite's light changes.
    const glm::u8vec4 grey{180, 180, 180, 170};
    const glm::vec3 foot{0.0f, 0.0f, 40.0f};
    const auto render = [&](bool lit, bool withLight, float falloff = 8.f) {
        auto engine = obskur::test::makeRenderEngine(kSky);
        obskur::test::setCameraTopLeft(*engine, {-120.0f, -60.0f});
        obskur::scene::Environment& env = engine->scene().environment();
        env.lit = lit;
        env.timeOfDay = 0.0f;
        env.ambient = 0.15f;
        if (withLight) {
            const entt::entity light = engine->scene().spawn({0.0f, 0.0f, 50.0f});
            engine->scene().registry().emplace<obskur::scene::Light>(
                light,
                obskur::scene::Light{.intensity = 2.0f, .radius = 48.0f, .falloff = falloff});
        }
        spawnTranslucent(*engine, foot, addImage(*engine, square(grey)), {4, 7});
        REQUIRE(engine->step(1));
        CHECK(obskur::gfx::debugCounters().errors == 0);
        return pixelAt(*engine, foot + glm::vec3(0.0f, 0.0f, 3.0f));
    };
    // Unlit: neutral light, a premultiplied blend of the decoded colours.
    const glm::u8vec4 unlit = render(false, false);
    const double a = 170.0 / 255.0;
    for (int c = 0; c < 3; ++c) {
        const int expected = encode(decode(grey[c]) * a + decode(kSky8[c]) * (1.0 - a));
        CAPTURE(c);
        CHECK(std::abs(int(unlit[c]) - expected) <= 1);
    }
    // Lit at night the sprite darkens to the ambient; a light near it brightens it again.
    const glm::u8vec4 dark = render(true, false);
    const glm::u8vec4 bright = render(true, true);
    CHECK(luma(dark) < luma(unlit));
    CHECK(luma(bright) > luma(dark) + 40);
    CHECK(luma(render(true, true, 0.f)) > luma(bright));
    CHECK(luma(render(true, true, 64.f)) < luma(bright));
}

TEST_CASE("translucent sprites draw far to near, whatever their order in the scene") {
    const glm::u8vec4 red{230, 40, 40, 170};
    const glm::u8vec4 blue{40, 40, 230, 170};
    const auto overlap = [&](bool redNear) {
        auto engine = obskur::test::makeRenderEngine(kSky);
        obskur::test::setCameraTopLeft(*engine, {-120.0f, -60.0f});
        const std::uint32_t r = addImage(*engine, square(red));
        const std::uint32_t b = addImage(*engine, square(blue));
        // The same projected spot: (t, t, 0) and (t + 2, t + 2, 2) project 2 px apart in sy and
        // differ in nearness by 6. Red is spawned first either way.
        const glm::vec3 nearFoot{10.0f, 10.0f, 4.0f};
        const glm::vec3 farFoot{8.0f, 8.0f, 2.0f};
        spawnTranslucent(*engine, redNear ? nearFoot : farFoot, r, {4, 7});
        spawnTranslucent(*engine, redNear ? farFoot : nearFoot, b, {4, 7});
        REQUIRE(engine->step(1));
        return pixelAt(*engine, {9.0f, 9.0f, 6.0f});
    };
    const glm::u8vec4 redOnTop = overlap(true);
    const glm::u8vec4 blueOnTop = overlap(false);
    CHECK(redOnTop.r > redOnTop.b);
    CHECK(blueOnTop.b > blueOnTop.r);
}

TEST_CASE("translucent sprites are hidden behind opaque ones") {
    using obskur::render::Layer;
    const glm::u8vec4 white{255, 255, 255, 255};
    const glm::u8vec4 smokeColour{200, 200, 200, 128};
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, {-120.0f, -60.0f});
    const auto wall = engine->atlas().add(square(white));
    REQUIRE(wall.has_value());
    // An opaque wall at (20, 20, 0), nearness 40: smoke right behind it (the same pixels,
    // nearness 28) and smoke in front of its right half (4 px to the right, nearness 52).
    engine->debugSprites().push_back(obskur::billboardSprite({20.0f, 20.0f, 0.0f}, {4, 7}, *wall));
    const std::uint32_t s = addImage(*engine, square(smokeColour));
    spawnTranslucent(*engine, {16.0f, 16.0f, -4.0f}, s, {4, 7});
    spawnTranslucent(*engine, {26.0f, 22.0f, 4.0f}, s, {4, 7});
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const auto& target = engine->lastTarget();
    const glm::ivec2 origin = engine->cameraView().origin;
    const glm::vec2 wallPos = obskur::project({20.0f, 20.0f, 0.0f});
    const int x = int(wallPos.x) - origin.x;
    const int y = int(wallPos.y) - origin.y;
    // The wall's left half has only the hidden smoke over it: exactly white. Its right half has
    // the front smoke too, which tints it.
    for (int dy = -8; dy < 0; ++dy) { // the sprite stands above its foot row
        for (int dx = -4; dx < 4; ++dx) {
            const glm::u8vec4 c = target.at(x + dx, y + dy);
            CAPTURE(dx);
            CAPTURE(dy);
            if (dx < 0) {
                CHECK(c == white);
            } else {
                CHECK(c.r < 255);
                CHECK(c.r > 200);
            }
        }
    }
}
