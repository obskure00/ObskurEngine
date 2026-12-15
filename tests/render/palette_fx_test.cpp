// Palette cycling and swaps (roadmap M8.6, ARCHITECTURE.md §9.11): key colours of a sprite and
// a terrain tile rotate through their cycle with the simulation clock, and a swap table recolours
// a hero, exactly and only on the key colours, at fixed times.

#include "render_fixture.hpp"
#include "support/golden.hpp"
#include "terrain_tiles.hpp"

#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "sim/fx/palette.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/tile_map.hpp"

#include <doctest/doctest.h>

#include <memory>
#include <vector>

namespace {

using obskur::assets::Image;
using obskur::fx::PaletteCycle;
using obskur::fx::PaletteSwap;
using obskur::render::AtlasRegion;

constexpr glm::vec4 kSky{20.0f / 255, 24.0f / 255, 36.0f / 255, 1.0f};
constexpr glm::vec2 kCameraTopLeft{-160.0f, -10.0f};
constexpr glm::vec3 kLavaFoot{56.0f, 40.0f, 0.0f};
constexpr glm::vec3 kHeroFoot{104.0f, 72.0f, 0.0f};
constexpr glm::u8vec4 kRim{60, 30, 30, 255}; // not a key: never changes

const std::vector<glm::u8vec3> kLava{{120, 20, 10}, {200, 50, 10}, {240, 120, 20}, {255, 210, 80}};
const glm::u8vec4 kWaterBase{40, 80, 140, 255};
const glm::u8vec4 kHeroBase{220, 60, 60, 255};

glm::u8vec3 rgb(glm::u8vec4 c) {
    return {c.r, c.g, c.b};
}

// 16 × 16: diagonal bands of the four lava keys inside a one-pixel rim.
Image lavaImage() {
    Image image(16, 16, kRim);
    for (int y = 1; y < 15; ++y)
        for (int x = 1; x < 15; ++x)
            image.set(x, y, glm::u8vec4(kLava[std::size_t((x + y) / 2 % 4)], 255));
    return image;
}

struct Scene {
    std::unique_ptr<obskur::Engine> engine;
    Image lava;
    Image hero;
    PaletteCycle lavaCycle{.keys = kLava, .stepSeconds = 0.1f};
    PaletteCycle waterCycle;
    PaletteSwap team;
};

std::unique_ptr<Scene> paletteScene() {
    auto s = std::make_unique<Scene>();
    s->engine = obskur::test::makeRenderEngine(kSky);
    obskur::Engine& e = *s->engine;
    obskur::test::setCameraTopLeft(e, kCameraTopLeft);
    obskur::gfx::resetDebugCounters();
    using obskur::test::tiles::makeTop;
    using obskur::test::tiles::shaded;
    // A pond whose three shades shimmer through one another.
    s->waterCycle = {
        .keys = {rgb(shaded(kWaterBase, 30)), rgb(kWaterBase), rgb(shaded(kWaterBase, -12))},
        .stepSeconds = 0.25f};
    const std::vector<Image> images{makeTop({70, 130, 60, 255}, 0), makeTop(kWaterBase, 3)};
    std::vector<AtlasRegion> tiles;
    for (const Image& image : images) {
        const auto r = e.atlas().add(image);
        REQUIRE(r.has_value());
        tiles.push_back(*r);
    }
    obskur::world::TerrainStyle style;
    style.tops = {{0}, {1}};
    style.tiles.resize(2);
    style.tiles[1].cycle = 2;
    obskur::world::TileMap map({.size = {10, 10}});
    map.fillTerrain({1, 5}, {5, 4}, 1);
    e.setTerrain(map, style, tiles);

    obskur::scene::Scene& scene = e.scene();
    scene.environment().lit = false;
    scene.palette().setCycle(1, s->lavaCycle);
    scene.palette().setCycle(2, s->waterCycle);
    // The hero's four shades of red become blue: a team colour.
    s->hero = obskur::test::tiles::makeHero(kHeroBase);
    for (const int shade : {-50, 0, 10, 20}) {
        const glm::u8vec4 from = shaded(kHeroBase, shade);
        s->team.pairs.push_back({rgb(from), rgb(shaded({40, 70, 220, 255}, shade))});
    }
    scene.palette().setSwap(1, s->team);

    s->lava = lavaImage();
    const std::uint32_t lava = e.addSpriteImage("test/lava", s->lava, nullptr);
    const std::uint32_t hero = e.addSpriteImage("test/team_hero", s->hero, nullptr);
    REQUIRE(lava != ~std::uint32_t{0});
    REQUIRE(hero != ~std::uint32_t{0});
    const auto l = scene.spawn(kLavaFoot);
    scene.registry().emplace<obskur::scene::Sprite>(
        l, obskur::scene::Sprite{.image = lava, .pivot = {8, 15}, .cycle = 1});
    const auto h = scene.spawn(kHeroFoot);
    scene.registry().emplace<obskur::scene::Sprite>(
        h, obskur::scene::Sprite{.image = hero, .pivot = {8, 23}, .swap = 1});
    return s;
}

// Every texel of `image` drawn at foot with pivot shows applyPalette of itself.
void checkExact(const Image& out, const Image& image, glm::vec3 foot, glm::ivec2 pivot,
                const PaletteCycle* cycle, int step, const PaletteSwap* swap) {
    const glm::ivec2 at =
        obskur::render::billboardSpritePos(foot, pivot) - glm::ivec2(kCameraTopLeft);
    int wrong = 0;
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            const glm::u8vec4 src = image.at(x, y);
            if (src.a == 0) continue;
            const glm::u8vec3 want = obskur::fx::applyPalette(rgb(src), cycle, step, swap);
            wrong += rgb(out.at(at.x + x, at.y + y)) == want ? 0 : 1;
        }
    }
    CHECK(wrong == 0);
}

} // namespace

TEST_CASE("golden: palette cycling and a team swap at fixed times") {
    // 9 and 21 steps: 0.15 s and 0.35 s, lava steps 1 and 3, water step 0 and 1.
    const struct {
        int steps;
        const char* golden;
    } frames[] = {{9, "palette_cycle_a"}, {21, "palette_cycle_b"}};
    Image first;
    for (const auto& f : frames) {
        auto s = paletteScene();
        REQUIRE(s->engine->step(f.steps));
        CHECK(obskur::gfx::debugCounters().errors == 0);
        const Image& out = s->engine->lastTarget();
        const double seconds = double(f.steps) / 60.0;
        const int lavaStep = obskur::fx::cycleStep(s->lavaCycle, seconds);
        CHECK(lavaStep == (f.steps == 9 ? 1 : 3));
        checkExact(out, s->lava, kLavaFoot, {8, 15}, &s->lavaCycle, lavaStep, nullptr);
        checkExact(out, s->hero, kHeroFoot, {8, 23}, nullptr, 0, &s->team);
        const auto golden =
            obskur::test::checkGolden(f.golden, out, 0, obskur::test::defaultGoldenConfig());
        CHECK_MESSAGE(golden.passed, golden.message);
        if (first.width == 0) {
            first = out;
        } else {
            // The pond shimmered too: its texels changed between the two times.
            int changed = 0;
            for (int y = 0; y < out.height; ++y)
                for (int x = 0; x < out.width; ++x) changed += out.at(x, y) != first.at(x, y);
            CHECK(changed > 200);
        }
    }
}

TEST_CASE("palette fx leave sprites without tables and non-key colours alone") {
    auto s = paletteScene();
    // Drop the tables' use from the sprites: they draw as authored.
    for (auto [e, sprite] : s->engine->scene().registry().view<obskur::scene::Sprite>().each()) {
        sprite.cycle = 0;
        sprite.swap = 0;
    }
    REQUIRE(s->engine->step(21));
    const Image& out = s->engine->lastTarget();
    checkExact(out, s->lava, kLavaFoot, {8, 15}, nullptr, 0, nullptr);
    checkExact(out, s->hero, kHeroFoot, {8, 23}, nullptr, 0, nullptr);
}
