// Light sprites and emitter slices (roadmap M5.7, ARCHITECTURE.md §9.7): a glowing tree's
// hand-drawn pool of light lights the ground around it but not the wall behind it, and a torch's
// `light:flame` slice light moves with its animation frames.

#include "lit_scene.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "sim/anim/animator.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>

namespace {

using obskur::assets::Image;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kSky8{28, 23, 41, 255};

// A small tree whose canopy glows: trunk, a round canopy, and glowing fruit-like specks.
Image tree(Image* emissive) {
    Image image(16, 28, {0, 0, 0, 0});
    *emissive = Image(16, 28, {0, 0, 0, 0});
    for (int y = 16; y < 28; ++y) {
        for (int x = 7; x < 9; ++x) image.set(x, y, {80, 58, 44, 255});
    }
    for (int y = 0; y < 18; ++y) {
        for (int x = 0; x < 16; ++x) {
            const float dx = float(x) + 0.5f - 8.0f;
            const float dy = float(y) + 0.5f - 9.0f;
            if (dx * dx + dy * dy > 56.0f) continue;
            const bool speck = (x * 7 + y * 5) % 11 == 0;
            image.set(x, y,
                      speck ? glm::u8vec4{190, 255, 210, 255} : glm::u8vec4{40, 110, 80, 255});
            if (speck) emissive->set(x, y, {120, 255, 170, 0});
        }
    }
    return image;
}

// The pool of light: an ellipse 56 × 28 whose alpha falls off in four steps toward its rim.
Image pool() {
    Image image(56, 28, {0, 0, 0, 0});
    for (int y = 0; y < 28; ++y) {
        for (int x = 0; x < 56; ++x) {
            const float dx = (float(x) + 0.5f - 28.0f) / 28.0f;
            const float dy = (float(y) + 0.5f - 14.0f) / 14.0f;
            const float d = std::sqrt(dx * dx + dy * dy);
            if (d >= 1.0f) continue;
            const int step = 1 + static_cast<int>((1.0f - d) * 4.0f); // 1..4
            image.set(x, y, {255, 255, 255, static_cast<std::uint8_t>(std::min(step, 4) * 60)});
        }
    }
    return image;
}

std::uint32_t addImage(obskur::Engine& engine, const Image& image) {
    const auto region = engine.atlas().add(image);
    REQUIRE(region.has_value());
    engine.spriteImages().push_back(*region);
    return static_cast<std::uint32_t>(engine.spriteImages().size() - 1);
}

std::unique_ptr<obskur::Engine> nightScene() {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, obskur::test::lit::kCameraTopLeft);
    obskur::test::lit::build(*engine);
    obskur::scene::Environment& env = engine->scene().environment();
    env.lit = true;
    env.timeOfDay = 0.0f;
    env.ambient = 0.15f;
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

// The glowing tree in front of the plateau's south face (y = 64), with or without its pool.
constexpr glm::vec3 kTreeFoot{80.0f, 76.0f, 0.0f};

std::unique_ptr<obskur::Engine> treeScene(bool withPool) {
    auto engine = nightScene();
    Image glow;
    const Image art = tree(&glow);
    const auto region = engine->atlas().add(art);
    REQUIRE(region.has_value());
    REQUIRE(engine->atlas().setEmissive(*region, glow));
    engine->spriteImages().push_back(*region);
    const auto treeImage = static_cast<std::uint32_t>(engine->spriteImages().size() - 1);
    auto& scene = engine->scene();
    const entt::entity e = scene.spawn(kTreeFoot);
    scene.registry().emplace<obskur::scene::Sprite>(
        e, obskur::scene::Sprite{.image = treeImage, .pivot = {7, 27}});
    if (withPool) {
        scene.registry().emplace<obskur::scene::LightSprite>(
            e, obskur::scene::LightSprite{.image = addImage(*engine, pool()),
                                          .pivot = {28, 14},
                                          .color = {120, 255, 170, 255},
                                          .intensity = 0.8f});
    }
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    CHECK(engine->renderStats().lightSprites == (withPool ? 1u : 0u));
    return engine;
}

} // namespace

TEST_CASE("golden: a glowing tree's light pool lights the ground but not the wall behind it") {
    obskur::gfx::resetDebugCounters();
    const auto lit = treeScene(true);
    const auto plain = treeScene(false);
    const auto golden = obskur::test::checkGolden("light_sprite_tree", lit->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    CHECK(lit->lastTarget().at(0, 0) == kSky8);
    // The ground inside the pool is brighter, and greener.
    for (const glm::vec3 ground : {glm::vec3{70.0f, 80.0f, 0.0f}, glm::vec3{88.0f, 84.0f, 0.0f}}) {
        CAPTURE(ground.x);
        const glm::u8vec4 a = pixelAt(*lit, ground);
        const glm::u8vec4 b = pixelAt(*plain, ground);
        CHECK(luma(a) > luma(b) + 20);
        CHECK(a.g - b.g > a.r - b.r);
    }
    // The south face behind the tree lies under the pool's rectangle (and inside its ellipse)
    // but above its z-span: unchanged.
    for (const float z : {4.0f, 6.0f}) {
        CAPTURE(z);
        CHECK(pixelAt(*lit, {80.0f, 64.0f, z}) == pixelAt(*plain, {80.0f, 64.0f, z}));
    }
}

TEST_CASE("golden: a torch's slice light moves with its frames") {
    auto engine = nightScene();
    REQUIRE(engine->assets().vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" /
                                         "fixtures" / "torch"));
    const auto sheet = engine->assets().loadNow<obskur::anim::SpriteSheet>("torch.json");
    REQUIRE(sheet.ready());
    constexpr glm::vec3 kFoot{112.0f, 72.0f, 0.0f};
    auto& scene = engine->scene();
    const entt::entity torch = scene.spawn(kFoot);
    scene.registry().emplace<obskur::scene::Sprite>(torch);
    auto& animator = scene.registry().emplace<obskur::anim::Animator>(torch);
    animator.sheet = sheet.id();
    animator.play("burn");

    // Frame 0 (the flame leans left) after one step; frame 2 (right) after 150 ms more twice.
    obskur::gfx::resetDebugCounters();
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    CHECK(engine->renderStats().lights == 1);
    const auto first = obskur::test::checkGolden("torch_slice_0", engine->lastTarget(), 0,
                                                 obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(first.passed, first.message);
    const glm::vec3 left = kFoot + glm::vec3(-10.0f, 10.0f, 0.0f);
    const glm::vec3 right = kFoot + glm::vec3(10.0f, -10.0f, 0.0f);
    const int left0 = luma(pixelAt(*engine, left));
    const int right0 = luma(pixelAt(*engine, right));
    REQUIRE(engine->step(18));
    CHECK(engine->renderStats().lights == 1);
    const auto third = obskur::test::checkGolden("torch_slice_2", engine->lastTarget(), 0,
                                                 obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(third.passed, third.message);
    const int left2 = luma(pixelAt(*engine, left));
    const int right2 = luma(pixelAt(*engine, right));
    CHECK(left0 > left2);
    CHECK(right2 > right0);
}
