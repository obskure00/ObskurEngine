// CPU picking (roadmap M10.1, ARCHITECTURE.md §9.12, §17): clicking a sprite in the editor's
// Viewport selects its entity through Engine::pickEntity. Over a frame of overlapping sprites,
// one with holes, every pixel's pick must name the sprite the GPU drew there.

#include "render_fixture.hpp"

#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <ostream> // doctest prints the captured std::string through operator<< (MSVC needs it)
#include <string>

namespace {

using obskur::Engine;
using obskur::assets::Image;
using obskur::test::makeRenderEngine;
using obskur::test::RenderEngineDesc;

constexpr glm::vec4 kClear{0.1f, 0.1f, 0.1f, 1.0f};

// A w × h block of one colour with a transparent window in the middle third.
Image block(int w, int h, glm::u8vec4 c) {
    Image image(w, h, c);
    for (int y = h / 3; y < 2 * h / 3; ++y) {
        for (int x = w / 3; x < 2 * w / 3; ++x) image.set(x, y, {0, 0, 0, 0});
    }
    return image;
}

// Which sprite a rendered colour belongs to: 0 red, 1 green, 2 blue, -1 the clear colour.
int classify(glm::u8vec4 c) {
    if (c.r > 120 && c.g < 80 && c.b < 80) return 0;
    if (c.g > 120 && c.r < 80 && c.b < 80) return 1;
    if (c.b > 120 && c.r < 80 && c.g < 80) return 2;
    return -1;
}

} // namespace

TEST_CASE("picking names the sprite drawn at every pixel, overlaps and holes included") {
    auto engine = makeRenderEngine(
        RenderEngineDesc{.clearColor = kClear, .window = {240, 135}, .resolution = {240, 135}});
    obskur::scene::Scene& scene = engine->scene();
    scene.environment().lit = false;
    const glm::u8vec4 colours[] = {{220, 40, 40, 255}, {40, 200, 40, 255}, {40, 60, 230, 255}};
    // Back to front: red behind green behind blue, each shifted so they overlap in a staircase.
    const glm::vec3 feet[] = {{60.0f, 40.0f, 0.0f}, {72.0f, 46.0f, 0.0f}, {84.0f, 52.0f, 0.0f}};
    entt::entity entities[3];
    for (int i = 0; i < 3; ++i) {
        const auto id = engine->addSpriteImage("test/pick_" + std::to_string(i),
                                               block(30, 36, colours[i]), nullptr);
        REQUIRE(id != ~std::uint32_t{0});
        entities[i] = scene.spawn(feet[i]);
        scene.registry().emplace<obskur::scene::Sprite>(
            entities[i], obskur::scene::Sprite{.image = id, .pivot = {15, 35}});
    }
    REQUIRE(engine->step(1));
    CHECK(engine->pickEntries().size() == 3);

    const Image& frame = engine->lastTarget();
    int checked[4] = {0, 0, 0, 0};
    int overlapsSeen = 0;
    for (int y = 0; y < frame.height; ++y) {
        for (int x = 0; x < frame.width; ++x) {
            const int drawn = classify(frame.at(x, y));
            const auto picked = engine->pickEntity({x, y});
            int pickedIndex = -1;
            for (int i = 0; i < 3; ++i) {
                if (picked && *picked == entities[i]) pickedIndex = i;
            }
            if (drawn != pickedIndex) {
                FAIL_CHECK("pixel (" << x << ", " << y << ") drew " << drawn << " but picked "
                                     << pickedIndex);
            }
            ++checked[drawn + 1];
            int covering = 0;
            for (const auto& p : engine->pickEntries()) {
                if (obskur::render::quadTexelAt(p.quad, {x, y})) ++covering;
            }
            if (covering > 1 && drawn >= 0) ++overlapsSeen;
        }
    }
    MESSAGE("background " << checked[0] << ", red " << checked[1] << ", green " << checked[2]
                          << ", blue " << checked[3] << " pixels; " << overlapsSeen
                          << " pixels where quads overlap");
    CHECK(checked[1] > 0);
    CHECK(checked[2] > 0);
    CHECK(checked[3] > 0);
    CHECK(overlapsSeen > 100);

    // Selection is the editor's state: it follows a click and clears for a destroyed entity.
    glm::ivec2 redCorner{-1, -1};
    for (const auto& p : engine->pickEntries()) {
        if (p.entity == static_cast<std::uint32_t>(entt::to_integral(entities[0]))) {
            redCorner = {p.quad.rect[0] + 1, p.quad.rect[1] + 1};
        }
    }
    const auto red = engine->pickEntity(redCorner);
    REQUIRE(red);
    CHECK(*red == entities[0]);
    engine->select(*red);
    engine->setOverlayVisible(true);
    engine->setEditorPanels(true, true);
    REQUIRE(engine->step(2)); // the Viewport and Console panels draw (dev builds)
    CHECK(engine->selected() == entities[0]);
    scene.destroyLater(entities[0]);
    REQUIRE(engine->step(1));
    CHECK_FALSE(engine->pickEntity(redCorner));
#if OBSKUR_EDITOR
    CHECK(engine->selected() == entt::null); // cleared by the overlay frame
#endif
    engine->setOverlayVisible(false);
}
