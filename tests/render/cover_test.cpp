// Ground cover (roadmap M8.3, ARCHITECTURE.md §11): tufts, flowers and pebbles scattered per
// cell with a seeded layout, baked into the terrain chunks, swaying with the wind and bending
// away from actors in whole-pixel rows.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/tile_map.hpp"
#include "tools/devart/devart.hpp"

#include <doctest/doctest.h>

#include <memory>
#include <set>
#include <vector>

namespace {

using obskur::assets::Image;
using obskur::render::AtlasRegion;
using obskur::world::TerrainStyle;
using obskur::world::TileId;
using obskur::world::TileMap;

constexpr glm::vec4 kSky{20.0f / 255, 24.0f / 255, 36.0f / 255, 1.0f};
// Where the actor stands: the middle of the meadow.
constexpr glm::vec3 kActor{80.0f, 80.0f, 0.0f};

// Tuft colours are blue-ish greens no grass top uses, so the tests can find them.
glm::u8vec4 tuftColour(int x, int y) {
    return {static_cast<std::uint8_t>(30 + x * 9), static_cast<std::uint8_t>(150 + y * 10), 210,
            255};
}

Image tuft() { // 5×8: blades fanning out
    Image image(5, 8, {0, 0, 0, 0});
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 5; ++x) {
            const bool blade = x == 2 || (y >= 3 && (x == 1 || x == 3)) || (y >= 5 && x != 2);
            if (blade) image.set(x, y, tuftColour(x, y));
        }
    }
    return image;
}

Image flower() { // 3×7: a stem and a head
    Image image(3, 7, {0, 0, 0, 0});
    for (int y = 2; y < 7; ++y) image.set(1, y, tuftColour(1, y));
    for (int x = 0; x < 3; ++x) image.set(x, 1, {250, 90, 200, 255});
    image.set(1, 0, {250, 90, 200, 255});
    return image;
}

Image pebble() { // 3×2: still
    Image image(3, 2, {130, 130, 140, 255});
    image.set(0, 0, {0, 0, 0, 0});
    return image;
}

bool isTuft(glm::u8vec4 c) {
    return c.b == 210 || (c.r == 250 && c.g == 90);
}

struct Meadow {
    std::unique_ptr<obskur::Engine> engine;
    std::set<std::uint32_t> art; // every colour the scene's images hold, plus the sky
};

std::uint32_t key(glm::u8vec4 c) {
    return std::uint32_t(c.r) | std::uint32_t(c.g) << 8 | std::uint32_t(c.b) << 16;
}

// A 10×10 flat meadow, every inner cell painted with ground cover. Unlit, so the drawn colours
// are the art's.
Meadow meadow(float wind, bool actor) {
    Meadow m;
    m.engine = obskur::test::makeRenderEngine(kSky);
    obskur::Engine& e = *m.engine;
    obskur::test::setCameraTopLeft(e, {-160.0f, -10.0f});
    obskur::gfx::resetDebugCounters();
    const obskur::devart::Output art = obskur::devart::generate(obskur::devart::kDefaultSeed);
    const obskur::devart::TerrainTile* grass = obskur::devart::findTerrainTile(art, "top_grass_0");
    REQUIRE(grass != nullptr);
    Image top(grass->size.x, grass->size.y);
    for (int y = 0; y < top.height; ++y)
        for (int x = 0; x < top.width; ++x)
            top.set(x, y, art.terrain.at(grass->pos.x + x, grass->pos.y + y));
    const std::vector<Image> images{top, tuft(), flower(), pebble()};
    std::vector<AtlasRegion> tiles;
    for (const Image& image : images) {
        const auto r = e.atlas().add(image);
        REQUIRE(r.has_value());
        tiles.push_back(*r);
        for (int y = 0; y < image.height; ++y)
            for (int x = 0; x < image.width; ++x)
                if (image.at(x, y).a > 0) m.art.insert(key(image.at(x, y)));
    }
    m.art.insert(key({20, 24, 36, 255}));
    TerrainStyle style;
    style.tops = {{0}};
    style.tiles.resize(4);
    for (std::size_t i = 0; i < 4; ++i)
        style.tiles[i].size =
            images[i].width > 0 ? glm::ivec2(images[i].width, images[i].height) : glm::ivec2(0);
    style.coverSets = {{.items = {{.tile = 1, .weight = 6.0f, .sway = 0.5f, .bend = 3.0f},
                                  {.tile = 2, .weight = 2.0f, .sway = 0.75f, .bend = 2.0f},
                                  {.tile = 3, .weight = 1.0f, .sway = 0.0f, .bend = 0.0f}}}};
    style.coverSeed = 7;
    TileMap map({.size = {10, 10}});
    for (int y = 1; y < 9; ++y)
        for (int x = 1; x < 9; ++x)
            map.addCover({.cell = {x, y}, .floor = 0, .set = 0, .density = 2.5f});
    e.setTerrain(map, style, tiles);
    obskur::scene::Environment& env = e.scene().environment();
    env.lit = false;
    env.windX = wind;
    env.windY = 0.0f;
    env.windGust = 0.0f;
    env.windSway = 5.0f;
    if (actor) {
        const auto a = e.scene().spawn(kActor);
        e.scene().registry().emplace<obskur::physics::Body>(a,
                                                            obskur::physics::Body{.radius = 4.0f});
    }
    return m;
}

void checkArtOnly(const Meadow& m, const Image& out) {
    int foreign = 0;
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) foreign += m.art.count(key(out.at(x, y))) == 0 ? 1 : 0;
    CHECK(foreign == 0);
}

} // namespace

TEST_CASE("golden: a scattered meadow, the same on every run") {
    std::uint64_t first = 0;
    for (int run = 0; run < 2; ++run) {
        Meadow m = meadow(0.0f, false);
        REQUIRE(m.engine->step(1));
        CHECK(obskur::gfx::debugCounters().errors == 0);
        const Image& out = m.engine->lastTarget();
        if (run == 0) {
            first = m.engine->lastTargetHash();
            const auto golden =
                obskur::test::checkGolden("meadow", out, 0, obskur::test::defaultGoldenConfig());
            CHECK_MESSAGE(golden.passed, golden.message);
            checkArtOnly(m, out);
            int tufts = 0;
            for (int y = 0; y < out.height; ++y)
                for (int x = 0; x < out.width; ++x) tufts += isTuft(out.at(x, y)) ? 1 : 0;
            CHECK(tufts > 500);
        } else {
            CHECK(m.engine->lastTargetHash() == first);
        }
    }
}

TEST_CASE("golden: cover bends away from an actor in whole pixels") {
    Image plain;
    {
        Meadow m = meadow(0.0f, false);
        REQUIRE(m.engine->step(1));
        plain = m.engine->lastTarget();
    }
    Meadow m = meadow(0.0f, true);
    REQUIRE(m.engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const Image& bent = m.engine->lastTarget();
    const auto golden =
        obskur::test::checkGolden("meadow_bent", bent, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    checkArtOnly(m, bent);
    // Only tufts near the actor moved: left of it they lean left, right of it right.
    const glm::vec2 at = obskur::project(kActor) - glm::vec2(-160.0f, -10.0f);
    double shiftLeft = 0.0, shiftRight = 0.0;
    int changed = 0, far = 0;
    for (int y = 0; y < bent.height; ++y) {
        // The mean x of tuft pixels on each side of the actor, before and after.
        double sums[2][2] = {{0, 0}, {0, 0}};
        int counts[2][2] = {{0, 0}, {0, 0}};
        for (int x = 0; x < bent.width; ++x) {
            const bool differs = plain.at(x, y) != bent.at(x, y);
            changed += differs ? 1 : 0;
            const glm::vec2 d = glm::vec2(float(x), float(y)) - at;
            if (differs && (std::abs(d.x) > 40.0f || std::abs(d.y) > 30.0f)) ++far;
            if (std::abs(d.y) > 16.0f || std::abs(d.x) > 30.0f) continue;
            const int side = float(x) < at.x ? 0 : 1;
            if (isTuft(plain.at(x, y))) {
                sums[side][0] += x;
                ++counts[side][0];
            }
            if (isTuft(bent.at(x, y))) {
                sums[side][1] += x;
                ++counts[side][1];
            }
        }
        for (int side = 0; side < 2; ++side) {
            if (counts[side][0] == 0 || counts[side][0] != counts[side][1]) continue;
            const double shift = (sums[side][1] - sums[side][0]) / counts[side][0];
            (side == 0 ? shiftLeft : shiftRight) += shift;
        }
    }
    CHECK(changed > 20);
    CHECK(far == 0);
    CHECK(shiftLeft < 0.0);
    CHECK(shiftRight > 0.0);
}

TEST_CASE("cover sways with the wind, keeping the art's colours") {
    Image calm;
    {
        Meadow m = meadow(0.0f, false);
        REQUIRE(m.engine->step(1));
        calm = m.engine->lastTarget();
    }
    Meadow m = meadow(20.0f, false); // 4 units of sway: 2 pixels for tufts, 3 for flowers
    REQUIRE(m.engine->step(1));
    const Image& windy = m.engine->lastTarget();
    checkArtOnly(m, windy);
    CHECK(windy.pixels != calm.pixels);
    // The tufts' mean x moves right (east wind leans right).
    double before = 0.0, after = 0.0;
    int nb = 0, na = 0;
    for (int y = 0; y < windy.height; ++y)
        for (int x = 0; x < windy.width; ++x) {
            if (isTuft(calm.at(x, y))) {
                before += x;
                ++nb;
            }
            if (isTuft(windy.at(x, y))) {
                after += x;
                ++na;
            }
        }
    REQUIRE(nb > 0);
    REQUIRE(na > 0);
    CHECK(after / na > before / nb + 0.3);
}
