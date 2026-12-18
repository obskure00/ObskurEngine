// Light sprites and emitter slices (roadmap M5.7, ARCHITECTURE.md §9.7): a glowing tree's
// hand-drawn pool of light lights the ground around it but not the wall behind it, and a torch's
// `light:flame` slice light moves with its animation frames.

#include "app/game_project.hpp"
#include "lit_scene.hpp"
#include "render/gbuffer.hpp"
#include "render_fixture.hpp"
#include "sim/scene/shadow.hpp"
#include "support/golden.hpp"
#include <limits>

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

TEST_CASE("local illumination fades smoothly across adjacent emitters and respects walls") {
    using namespace obskur;
    auto engine = nightScene();
    engine->debugSprites().clear(); // Sample the floor, without foreground billboards.
    engine->setDebugView(render::DebugView::Light);
    auto& world = engine->scene();
    auto& reg = world.registry();
    const auto left = world.spawn({28, 88, 16});
    const auto right = world.spawn({60, 88, 16});
    for (auto e : {left, right})
        reg.emplace<scene::Light>(
            e, scene::Light{
                   .color = {255, 255, 255, 255}, .intensity = .45f, .radius = 40, .falloff = 1.f});
    auto& a = reg.get<scene::Light>(left);
    auto& b = reg.get<scene::Light>(right);
    // Debug output is encoded for display. Compare additive energy in linear light.
    auto sample = [&](int x) {
        return int(std::round(255.f * scene::srgbToLinear(pixelAt(*engine, {float(x), 88, 0}).r)));
    };
    a.enabled = b.enabled = false;
    REQUIRE(engine->step(1));
    int dark = sample(44);
    a.enabled = true;
    REQUIRE(engine->step(1));
    const int first = sample(44) - dark;
    CHECK(first > 10);
    CHECK(sample(72) == dark);
    const auto broad = engine->lastTarget();
    a.falloff = 8;
    REQUIRE(engine->step(1));
    const auto standard = engine->lastTarget();
    const auto middle = sample(44);
    CHECK(middle < first + dark);
    a.falloff = 64;
    REQUIRE(engine->step(1));
    CHECK(sample(44) < middle);
    auto tight = engine->lastTarget();
    for (auto value : {-2.f, 88.f, std::numeric_limits<float>::quiet_NaN()}) {
        a.falloff = value;
        REQUIRE(engine->step(1));
        if (value < 0) {
            auto clamped = engine->lastTarget();
            a.falloff = 0;
            REQUIRE(engine->step(1));
            CHECK(engine->lastTarget() == clamped);
        } else
            CHECK(engine->lastTarget() == (value > 64 ? tight : standard));
    }
    a.falloff = 1;
    b.enabled = true;
    a.enabled = false;
    REQUIRE(engine->step(1));
    const int second = sample(44) - dark;
    CHECK(second > 10);
    a.enabled = true;
    REQUIRE(engine->step(1));
    CHECK(std::abs(sample(44) - dark - first - second) <= 2);
    for (int x = 29; x <= 60; ++x) {
        CAPTURE(x);
        CHECK(sample(x) > dark + 20);
        CHECK(std::abs(sample(x) - sample(x - 1)) < 14);
    }
    b.enabled = false;
    REQUIRE(engine->step(1));
    CHECK(engine->lastTarget() == broad);
    const auto wall = world.spawn({36, 88, 0});
    reg.emplace<scene::Occluder>(
        wall,
        scene::Occluder{.shape = scene::OccluderShape::Box, .halfExtents = {2, 12}, .top = 24});
    a.shadows = true;
    REQUIRE(engine->step(1));
    CHECK(sample(44) == dark);
    CHECK(sample(28) > dark);
    a.shadows = false;
    REQUIRE(engine->step(1));
    CHECK(sample(44) == dark + first);
}

TEST_CASE("local illumination at dusk separates emissive canopy, chapel lamp and window pattern") {
    using namespace obskur;
    if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    for (int scale : {1, 4}) {
        CAPTURE(scale);
        const auto game = src / (scale == 1 ? "games/courtyard" : "games/courtyard-dusk");
        auto desc = playerMain({}, nullptr, game.string(), (src / "assets").string());
        desc.render.scaleMode = ScaleMode::IntegerLetterbox;
        auto engine = Engine::create(desc, {.hidden = true, .captureFrames = true});
        REQUIRE(engine);
        REQUIRE(desc.start);
        desc.start(*engine);
        auto& world = engine->scene();
        auto& reg = world.registry();
        auto& env = world.environment();
        env.timeOfDay = 19;
        env.ambient = .46f;
        env.skyColor = {155, 169, 255};
        env.lightBands = 0;
        entt::entity treeId = entt::null, lampId = entt::null;
        for (auto [e, n] : reg.view<scene::Name>().each()) {
            if (n.name == "tree2") treeId = e;
            if (n.name == "doorlight") lampId = e;
        }
        REQUIRE(reg.valid(treeId));
        REQUIRE(reg.valid(lampId));
        const auto p = reg.get<scene::Transform>(treeId);
        std::string error;
        auto ember = engine->spawnPrefab("prefabs/EmberTree.json", {p.x, p.y, p.z}, &error);
        REQUIRE_MESSAGE(reg.valid(ember), error);
        auto pattern = engine->spawnPrefab("prefabs/WindowPool.json", {187, 144, 16}, &error);
        REQUIRE_MESSAGE(reg.valid(pattern), error);
        engine->assets().waitAll();
        reg.get<scene::BlobShadow>(ember).enabled = false;
        auto& lamp = reg.get<scene::Light>(lampId);
        lamp.shadows = true;
        lamp.intensity = 3;
        lamp.falloff = 3;
        auto& window = reg.get<scene::LightSprite>(pattern);
        auto draw = [&](bool canopy, bool torch, bool panes) {
            reg.get<scene::Sprite>(treeId).visible = !canopy;
            reg.get<scene::Sprite>(ember).visible = canopy;
            lamp.enabled = torch;
            window.enabled = panes;
            REQUIRE(engine->step(2));
            CHECK(engine->renderStats().lights == unsigned(canopy) + unsigned(torch));
            CHECK(engine->renderStats().lightSprites == unsigned(panes));
            return engine->lastTarget();
        };
        const auto dark = draw(false, false, false);
        const auto canopy = draw(true, false, false);
        auto gain = [&](const Image& image, int x, int y, int w, int h) {
            int count = 0;
            for (int j = y * scale; j < (y + h) * scale; ++j)
                for (int i = x * scale; i < (x + w) * scale; ++i)
                    if (luma(image.at(i, j)) > luma(dark.at(i, j)) + 10) ++count;
            return count;
        };
        REQUIRE(dark.width == 240 * scale);
        REQUIRE(dark.height == 135 * scale);
        CHECK(gain(canopy, 49, 55, 7, 13) > 0);
        CHECK(gain(canopy, 72, 65, 21, 11) > 0);
        REQUIRE(engine->players().size() == 1);
        auto riderLight = [&](const Image& image) {
            int brighter = 0;
            for (int y = 44 * scale; y < 80 * scale; ++y)
                for (int x = 100 * scale; x < 140 * scale; ++x)
                    if (engine->pickEntity({x, y}) == engine->players().front() &&
                        luma(image.at(x, y)) > luma(dark.at(x, y)) + 10)
                        ++brighter;
            return brighter;
        };
        const int riderGain = riderLight(canopy);
        REQUIRE(riderGain > 0);
        // Insert a wall between the canopy emitter and rider. The Aseprite
        // slice must opt into tracing, while the branches remain emissive.
        const auto divider = world.spawn({144, 166, 0});
        auto& wall = reg.emplace<scene::Occluder>(
            divider,
            scene::Occluder{.shape = scene::OccluderShape::Box, .halfExtents = {4, 40}, .top = 90});
        const auto blocked = draw(true, false, false);
        CHECK(riderLight(blocked) == 0);
        CHECK(gain(blocked, 49, 55, 7, 13) > 0);
        wall.enabled = false;
        CHECK(draw(true, false, false) == canopy);
        auto glow = engine->gbuffer().read(2);
        int lit = 0;
        for (std::size_t i = 0; i < glow.pixels.size(); i += 4)
            if (glow.pixels[i] > 0) ++lit;
        CHECK(lit > 30);
        const auto panes = draw(false, false, true);
        CHECK(gain(panes, 140, 68, 46, 26) > 0);
        CHECK(gain(panes, 25, 20, 80, 54) == 0);
        const auto torch = draw(false, true, false);
        CHECK(gain(torch, 142, 40, 47, 38) > 0);
        CHECK(gain(torch, 25, 20, 60, 54) == 0);
        const auto combined = draw(true, true, true);
        CHECK_FALSE(combined == canopy);
        CHECK_FALSE(combined == panes);
        CHECK_FALSE(combined == torch);
        auto result = test::checkGolden(scale == 1 ? "orchard_glow" : "orchard_dense_glow",
                                        combined, 0, test::defaultGoldenConfig());
        CHECK_MESSAGE(result.passed, result.message);
        CHECK(draw(false, false, false) == dark);
    }
}
