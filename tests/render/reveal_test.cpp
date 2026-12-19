// Occlusion reveal (roadmap M8.7, ARCHITECTURE.md §4.6): a canopy in front of the player is
// dithered out around them, screen-door fashion, so they stay visible; canopies behind them and
// pixels outside the circle are left alone.

#include "render_fixture.hpp"
#include "support/golden.hpp"
#include "terrain_tiles.hpp"

#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "sim/fx/reveal.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/tile_map.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <memory>
#include <vector>

namespace {

using obskur::assets::Image;
using obskur::render::AtlasRegion;

constexpr glm::vec4 kSky{20.0f / 255, 24.0f / 255, 36.0f / 255, 1.0f};
constexpr glm::vec2 kCameraTopLeft{-160.0f, -10.0f};
constexpr glm::vec3 kHero{88.0f, 76.0f, 0.0f};
constexpr glm::vec3 kFrontCanopy{100.0f, 92.0f, 0.0f}; // nearer than the hero, covering them
constexpr glm::vec3 kBackCanopy{70.0f, 50.0f, 0.0f};   // farther, overlapping the circle
constexpr glm::u8vec4 kHeroColour{230, 60, 60, 255};
constexpr float kRadius = 24.0f;
constexpr float kHeight = 12.0f;

Image canopy(glm::u8vec4 base) { // 40 × 40 leaves
    Image image(40, 40);
    for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 40; ++x)
            image.set(x, y, obskur::test::tiles::shaded(base, ((x * 7 + y * 3) % 5) * 6));
    return image;
}

glm::ivec2 topLeft(glm::vec3 foot, glm::ivec2 pivot) {
    return obskur::render::billboardSpritePos(foot, pivot) - glm::ivec2(kCameraTopLeft);
}

std::unique_ptr<obskur::Engine> grove(bool reveal) {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::Engine& e = *engine;
    obskur::test::setCameraTopLeft(e, kCameraTopLeft);
    obskur::gfx::resetDebugCounters();
    const auto grass = e.atlas().add(obskur::test::tiles::makeTop({70, 130, 60, 255}, 0));
    REQUIRE(grass.has_value());
    obskur::world::TerrainStyle style;
    style.tops = {{0}};
    e.setTerrain(obskur::world::TileMap({.size = {10, 10}}), style,
                 std::vector<AtlasRegion>{*grass});
    obskur::scene::Scene& scene = e.scene();
    scene.environment().lit = false;
    const auto sprite = [&](glm::vec3 foot, const Image& image, glm::ivec2 pivot, bool revealable,
                            const char* name) {
        const std::uint32_t id = e.addSpriteImage(name, image, nullptr);
        REQUIRE(id != ~std::uint32_t{0});
        const auto entity = scene.spawn(foot);
        scene.registry().emplace<obskur::scene::Sprite>(
            entity, obskur::scene::Sprite{.image = id, .pivot = pivot, .reveal = revealable});
        return entity;
    };
    const auto hero = sprite(kHero, obskur::test::tiles::makeHero(kHeroColour), {8, 23}, false,
                             "test/hidden_hero");
    sprite(kFrontCanopy, canopy({30, 90, 40, 255}), {20, 39}, true, "test/front_canopy");
    sprite(kBackCanopy, canopy({40, 70, 90, 255}), {20, 39}, true, "test/back_canopy");
    scene.registry().emplace<obskur::fx::RevealFocus>(
        hero, obskur::fx::RevealFocus{
                  .radius = kRadius, .height = kHeight, .strength = 0.75f, .enabled = reveal});
    return engine;
}

bool isHero(glm::u8vec4 c) {
    return c.r > 150 && c.g < 120;
}

} // namespace

TEST_CASE("golden: the player shows through a canopy in front of them") {
    // One engine at a time: each owns the current GL context.
    Image hidden;
    {
        auto engine = grove(false);
        REQUIRE(engine->step(1));
        hidden = engine->lastTarget();
    }
    auto engine = grove(true);
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const Image& out = engine->lastTarget();

    const glm::ivec2 foot = topLeft(kHero, {0, 0});
    const glm::vec2 centre{float(foot.x) + 0.5f, float(foot.y) + 0.5f - kHeight};
    const glm::ivec2 front = topLeft(kFrontCanopy, {20, 39});
    const glm::ivec2 back = topLeft(kBackCanopy, {20, 39});
    int heroHidden = 0;
    int heroShown = 0;
    int changed = 0;
    int stray = 0;
    int backChanged = 0;
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            heroHidden += isHero(hidden.at(x, y));
            heroShown += isHero(out.at(x, y));
            if (out.at(x, y) == hidden.at(x, y)) continue;
            ++changed;
            const float d = glm::length(glm::vec2(x, y) + 0.5f - centre);
            const bool onFront =
                x >= front.x && x < front.x + 40 && y >= front.y && y < front.y + 40;
            stray += d < kRadius && onFront ? 0 : 1;
            const bool onBack = x >= back.x && x < back.x + 40 && y >= back.y && y < back.y + 40;
            backChanged += onBack && !onFront ? 1 : 0;
        }
    }
    CHECK(heroHidden == 0); // the canopy covers the hero completely
    CHECK(heroShown > 40);  // through the screen door
    CHECK(changed > 100);
    CHECK(stray == 0);
    CHECK(backChanged == 0); // behind the hero: not revealed
    // The middle of the circle keeps a quarter of the canopy: a screen door, not a hole.
    int kept = 0;
    int inner = 0;
    for (int y = int(centre.y) - 6; y < int(centre.y) + 6; ++y) {
        for (int x = int(centre.x) - 6; x < int(centre.x) + 6; ++x) {
            ++inner;
            kept += out.at(x, y) == hidden.at(x, y) ? 1 : 0;
        }
    }
    CHECK(kept * 4 == inner);
    const auto golden =
        obskur::test::checkGolden("reveal", out, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}

TEST_CASE("reveal leaves every pixel intact when standing just in front of a trunk") {
    using namespace obskur;
    auto engine = grove(false);
    auto& level = engine->scene();
    auto& reg = level.registry();
    const auto actor = reg.view<fx::RevealFocus>().front();
    auto& focus = reg.get<fx::RevealFocus>(actor);
    for (float offset : {4.f, 0.f, -4.f}) {
        CAPTURE(offset);
        level.teleport(actor, kFrontCanopy + glm::vec3(offset, offset, 0));
        focus.enabled = false;
        REQUIRE(engine->step(2));
        const auto opaque = engine->lastTarget();
        focus.enabled = true;
        REQUIRE(engine->step(2));
        CHECK((opaque == engine->lastTarget()) == (offset >= 0));
    }
}
