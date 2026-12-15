// Segment uprights (roadmap M4.6, ARCHITECTURE.md §4.6): a fence running diagonally across the
// ground (along x + 2y = 184, with a gap), drawn as repeated sections on the vertical plane
// through its segment. A character stands behind it, in the gap and in front of it.

#include "render_fixture.hpp"
#include "support/golden.hpp"
#include "terrain_tiles.hpp"

#include "gfx/debug.hpp"
#include "sim/scene/components.hpp"
#include "sim/world/tile_map.hpp"

#include <doctest/doctest.h>

#include <ostream>
#include <string>

namespace {

using obskur::assets::Image;
using namespace obskur::test::tiles;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kPost{90, 60, 40, 255};
constexpr glm::u8vec4 kRail{150, 110, 70, 255};

// One fence section for a step of (8, −4) in the world: (12, 2) on screen. A post at the start
// (pivot (0, 15) on its foot) and two rails that drop 2 pixels over the 12.
Image fenceSection() {
    Image image(12, 18);
    for (int y = 0; y < 16; ++y) {
        if (y >= 2) {
            image.set(0, y, kPost);
            image.set(1, y, kPost);
        }
    }
    for (int x = 0; x < 12; ++x) {
        const int drop = (x + 3) / 6;
        image.set(x, 5 + drop, kRail);
        image.set(x, 10 + drop, kRail);
    }
    return image;
}

const char* const kNames[] = {"segment_fence_behind", "segment_fence_gap", "segment_fence_front"};
const glm::vec3 kHero[] = {{64.0f, 48.0f, 0.0f}, {96.0f, 44.0f, 0.0f}, {80.0f, 64.0f, 0.0f}};

} // namespace

TEST_CASE("golden: a character behind, in the gap of and in front of a diagonal fence") {
    for (int shot = 0; shot < 3; ++shot) {
        CAPTURE(shot);
        auto engine = obskur::test::makeRenderEngine(kSky);
        obskur::test::setCameraTopLeft(*engine, {-80.0f, 0.0f});
        obskur::gfx::resetDebugCounters();
        const Tiles tiles(*engine);
        engine->setTerrain(obskur::world::TileMap({.size = {10, 10}}), Tiles::style(),
                           tiles.regions);

        auto fence = engine->assets().add<Image>("fence", fenceSection());
        auto& scene = engine->scene();
        auto& reg = scene.registry();
        const auto piece = [&](glm::vec3 foot, glm::vec2 b) {
            const entt::entity e = scene.spawn(foot);
            reg.emplace<obskur::scene::Sprite>(
                e, obskur::scene::Sprite{.image = fence.id(),
                                         .pivot = {0, 15},
                                         .kind = obskur::scene::SpriteKind::Segment});
            reg.emplace<obskur::scene::SegmentProp>(
                e, obskur::scene::SegmentProp{.b = b, .section = 8.944272f, .height = 12.0f});
        };
        piece({40.0f, 72.0f, 0.0f}, {48.0f, -24.0f}); // six sections
        piece({104.0f, 40.0f, 0.0f}, {32.0f, -16.0f}); // four sections, after a 16-unit gap

        const Image hero = makeHero({220, 60, 60, 255});
        const auto r = engine->atlas().add(hero);
        REQUIRE(r.has_value());
        engine->debugSprites().push_back(obskur::billboardSprite(kHero[shot], {8, 23}, *r));
        REQUIRE(engine->step(1));
        CHECK(obskur::gfx::debugCounters().errors == 0);
        const auto golden = obskur::test::checkGolden(kNames[shot], engine->lastTarget(), 0,
                                                      obskur::test::defaultGoldenConfig());
        CHECK_MESSAGE(golden.passed, golden.message);

        const glm::ivec2 origin = engine->cameraView().origin;
        const auto at = [&](glm::ivec2 w) {
            return engine->lastTarget().at(w.x - origin.x, w.y - origin.y);
        };
        const auto heroPixel = [&](glm::ivec2 screen) {
            // The hero's texel drawn at a screen pixel: its pivot texel lands on the row above
            // the foot pixel's corner (billboardSprite).
            const glm::ivec2 foot{int(kHero[shot].x - kHero[shot].y),
                                  int((kHero[shot].x + kHero[shot].y) / 2 - kHero[shot].z)};
            return hero.at(screen.x - foot.x + 8, screen.y - foot.y + 24);
        };
        if (shot == 0) {
            // Behind: the fence's lower rail crosses the hero (foot (16, 56)) and hides it.
            // The section starting at (56, 64) (screen (−8, 60)) draws its lower rail at
            // rows 50–52 on screen.
            const glm::ivec2 p{16, 51};
            CHECK(at(p) != heroPixel(p));
        } else if (shot == 2) {
            // In front: the hero (foot (16, 72)) covers the rails behind it.
            const glm::ivec2 p{16, 59};
            CHECK(at(p) == heroPixel(p));
        }
    }
}
