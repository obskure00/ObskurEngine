// Water and reflections (roadmap M8.5, ARCHITECTURE.md §11): reflective sprites mirror into
// water tiles only, flipped below their foot, tinted toward the water and fading, with rows that
// ripple sideways by whole pixels; water glints under lights as wet ground does.

#include "render_fixture.hpp"
#include "support/golden.hpp"
#include "terrain_tiles.hpp"

#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/tile_map.hpp"

#include <doctest/doctest.h>

#include <memory>
#include <vector>

namespace {

using obskur::assets::Image;
using obskur::render::AtlasRegion;
using obskur::world::TerrainStyle;
using obskur::world::TileMap;

constexpr glm::vec4 kSky{20.0f / 255, 24.0f / 255, 36.0f / 255, 1.0f};
constexpr glm::vec2 kCameraTopLeft{-160.0f, -10.0f};
// A hero on the grass at the pool's north shore, and one far from any water.
constexpr glm::vec3 kShore{88.0f, 76.0f, 0.0f};
constexpr glm::vec3 kDry{24.0f, 24.0f, 0.0f};

struct Pool {
    bool reflect = true;
    bool lit = false;
    float ripple = 0.0f;
};

// A 10×10 meadow with a pool in cells x 2–8, y 5–8.
std::unique_ptr<obskur::Engine> pool(const Pool& p) {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::Engine& e = *engine;
    obskur::test::setCameraTopLeft(e, kCameraTopLeft);
    obskur::gfx::resetDebugCounters();
    using obskur::test::tiles::makeTop;
    const std::vector<Image> images{makeTop({70, 130, 60, 255}, 0), makeTop({40, 80, 140, 255}, 3)};
    std::vector<AtlasRegion> tiles;
    for (const Image& image : images) {
        const auto r = e.atlas().add(image);
        REQUIRE(r.has_value());
        tiles.push_back(*r);
    }
    TerrainStyle style;
    style.tops = {{0}, {1}};
    style.tiles.resize(2);
    style.tiles[1].water = true;
    TileMap map({.size = {10, 10}});
    map.fillTerrain({2, 5}, {7, 4}, 1);
    e.setTerrain(map, style, tiles);

    obskur::scene::Scene& scene = e.scene();
    obskur::scene::Environment& env = scene.environment();
    env.lit = p.lit;
    env.rippleAmplitude = p.ripple;
    env.rippleHz = 0.5f;
    const auto hero = [&](glm::vec3 at, glm::u8vec4 colour, const char* name) {
        const std::uint32_t image =
            e.addSpriteImage(name, obskur::test::tiles::makeHero(colour), nullptr);
        REQUIRE(image != ~std::uint32_t{0});
        const auto entity = scene.spawn(at);
        scene.registry().emplace<obskur::scene::Sprite>(
            entity, obskur::scene::Sprite{.image = image, .pivot = {8, 23}, .reflect = p.reflect});
    };
    hero(kShore, {220, 60, 60, 255}, "test/shore_hero");
    hero(kDry, {230, 200, 60, 255}, "test/dry_hero");
    return engine;
}

glm::ivec2 topLeftOf(glm::vec3 foot) {
    return obskur::render::billboardSpritePos(foot, {8, 23}) - glm::ivec2(kCameraTopLeft);
}

} // namespace

TEST_CASE("reflections appear only on water, below the reflective sprite") {
    // One engine at a time: each owns the current GL context.
    Image still;
    {
        auto engine = pool({.reflect = false});
        REQUIRE(engine->step(1));
        still = engine->lastTarget();
    }
    auto engine = pool({.reflect = true});
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    CHECK(engine->renderStats().reflectionQuads == 2u); // both drawn; one finds no water
    const Image& out = engine->lastTarget();
    const glm::ivec2 shore = topLeftOf(kShore);
    const int footRow = shore.y + 23;
    int changed = 0;
    int stray = 0;
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            if (out.at(x, y) == still.at(x, y)) continue;
            ++changed;
            const bool under = x >= shore.x && x < shore.x + 16 && y > footRow && y <= footRow + 24;
            stray += under ? 0 : 1;
        }
    }
    CHECK(changed > 100);
    CHECK(stray == 0);
    // The reflection is mirrored: beside the hero's head (rows 0–7, columns 0–3 and 12–15 are
    // empty) is the far end of it, rows footRow + 17 … + 24, and the gap between the legs (rows
    // 20–23, columns 7–8) is its first rows; those pixels show the water as before.
    for (int y = footRow + 17; y <= footRow + 24; ++y) {
        for (int x : {0, 1, 2, 3, 12, 13, 14, 15}) {
            CHECK(out.at(shore.x + x, y) == still.at(shore.x + x, y));
        }
    }
    for (int y = footRow + 1; y <= footRow + 4; ++y) {
        for (int x : {7, 8}) CHECK(out.at(shore.x + x, y) == still.at(shore.x + x, y));
    }
    // Near the foot the reflection covers the full width (no gap there).
    CHECK(out.at(shore.x + 8, footRow + 8) != still.at(shore.x + 8, footRow + 8));
    const auto golden =
        obskur::test::checkGolden("reflections", out, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}

TEST_CASE("golden: rippled reflections in the evening, with a lamp glinting on the water") {
    auto engine = pool({.reflect = true, .lit = true, .ripple = 1.0f});
    obskur::scene::Environment& env = engine->scene().environment();
    env.timeOfDay = 19.0f;
    env.lightBands = 6;
    auto& scene = engine->scene();
    const auto lamp = scene.spawn({64.0f, 72.0f, 12.0f});
    scene.registry().emplace<obskur::scene::Light>(
        lamp,
        obskur::scene::Light{.color = {255, 190, 120, 255}, .intensity = 1.5f, .radius = 80.0f});
    REQUIRE(engine->step(30));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const auto golden = obskur::test::checkGolden("reflections_ripple", engine->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}

TEST_CASE("the ripple shifts reflected rows by whole pixels over time") {
    const auto frame = [](int steps) {
        auto engine = pool({.reflect = true, .ripple = 2.0f});
        REQUIRE(engine->step(steps));
        return engine->lastTarget();
    };
    const Image a = frame(1);
    const Image b = frame(40);
    const glm::ivec2 shore = topLeftOf(kShore);
    const int footRow = shore.y + 23;
    int differing = 0;
    for (int y = footRow + 1; y <= footRow + 24; ++y)
        for (int x = shore.x - 2; x < shore.x + 18; ++x) differing += a.at(x, y) != b.at(x, y);
    CHECK(differing > 10);
}
