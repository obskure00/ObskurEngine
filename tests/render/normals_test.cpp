// Normal and emissive maps (roadmap M5.2, ARCHITECTURE.md §9.4, §9.6): the parallel material
// arrays feed the G-buffer's N (encoded world normal, specular in alpha) and E. Every quad's
// tangent-to-world basis comes from its nearness plane; texels without a normal map get the
// surface's analytic normal, billboards (0.42, 0.42, 0.8).

#include "render_fixture.hpp"
#include "support/golden.hpp"
#include "terrain_tiles.hpp"

#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "render/gbuffer.hpp"
#include "render/surface.hpp"
#include "sim/world/tile_map.hpp"
#include "tools/devart/devart.hpp"

#include <doctest/doctest.h>

#include <glm/geometric.hpp>

#include <cmath>
#include <ostream>
#include <string>
#include <vector>

namespace {

using obskur::NearnessPlane;
using obskur::assets::Image;
using obskur::render::AtlasRegion;
using obskur::world::CellShape;
using obskur::world::TileId;
using obskur::world::TileMap;
namespace devart = obskur::devart;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

bool near(glm::vec3 a, glm::vec3 b) {
    return glm::length(a - b) < 1e-5f;
}

glm::u8vec4 encoded(glm::vec3 n, std::uint8_t specular = 0) {
    const glm::vec3 e = obskur::render::encodeNormal(n);
    return {std::uint8_t(e.x), std::uint8_t(e.y), std::uint8_t(e.z), specular};
}

AtlasRegion sub(const AtlasRegion& sheet, glm::ivec2 pos, glm::ivec2 size) {
    AtlasRegion r = sheet;
    r.pos += pos;
    r.size = r.capacity = size;
    return r;
}

// A lantern on a post: the glass glows (emissive), the metal cap shines (specular).
constexpr glm::u8vec4 kPost{70, 60, 55, 255};
constexpr glm::u8vec4 kGlass{200, 170, 90, 255};
constexpr glm::u8vec4 kGlow{255, 190, 80, 255};
Image lantern(Image* emissive) {
    Image image(8, 20);
    *emissive = Image(8, 20, {0, 0, 0, 0});
    for (int y = 0; y < 20; ++y) {
        for (int x = 0; x < 8; ++x) {
            if (y < 2 && x >= 1 && x < 7) {
                image.set(x, y, kPost);
                emissive->set(x, y, {0, 0, 0, 220}); // the cap: specular, no glow
            } else if (y >= 2 && y < 8 && x >= 1 && x < 7) {
                image.set(x, y, kGlass);
                emissive->set(x, y, {kGlow.r, kGlow.g, kGlow.b, 0});
            } else if (y >= 8 && x >= 3 && x < 5) {
                image.set(x, y, kPost);
            }
        }
    }
    return image;
}

} // namespace

TEST_CASE("surface bases from nearness planes match §9.6") {
    using obskur::render::surfaceBasis;
    const float h = std::sqrt(0.5f);
    const auto flat = surfaceBasis(obskur::flatPlane(16.0f));
    CHECK(near(flat.right, {h, -h, 0}));
    CHECK(near(flat.up, {-h, -h, 0}));
    CHECK(near(flat.toward, {0, 0, 1}));
    const auto south = surfaceBasis(obskur::southFacePlane(32.0f));
    CHECK(near(south.right, {1, 0, 0}));
    CHECK(near(south.up, {0, 0, 1}));
    CHECK(near(south.toward, {0, 1, 0}));
    const auto east = surfaceBasis(obskur::eastFacePlane(32.0f));
    CHECK(near(east.right, {0, -1, 0}));
    CHECK(near(east.up, {0, 0, 1}));
    CHECK(near(east.toward, {1, 0, 0}));
    const auto billboard = surfaceBasis(obskur::billboardPlane(40.0f, 8.0f));
    CHECK(near(billboard.right, {h, -h, 0}));
    CHECK(near(billboard.up, {0, 0, 1}));
    CHECK(near(billboard.toward, {h, h, 0}));
    // A ramp rising north (z grows as y falls): its normal leans south and up.
    const auto ramp =
        obskur::planeThrough({0.0f, 16.0f, 0.0f}, {16.0f, 16.0f, 0.0f}, {0.0f, 0.0f, 16.0f});
    REQUIRE(ramp.has_value());
    CHECK(near(surfaceBasis(*ramp).toward, glm::normalize(glm::vec3(0, 1, 1))));

    CHECK(near(obskur::render::defaultNormal(obskur::billboardPlane(0.0f, 0.0f)),
               glm::normalize(glm::vec3(0.42f, 0.42f, 0.8f))));
    CHECK(near(obskur::render::defaultNormal(obskur::southFacePlane(0.0f)), {0, 1, 0}));
    // A tangent-space normal leaning right on a south face leans east.
    CHECK(near(obskur::render::worldNormal(south, {1, 0, 1}), glm::normalize(glm::vec3(1, 1, 0))));
}

TEST_CASE("golden: G-buffer normals and emissive of devart terrain, characters and a lantern") {
    auto engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*engine, {-160.0f, -40.0f});
    obskur::gfx::resetDebugCounters();

    // The devart terrain and character with their analytic normal maps.
    const devart::Output art = devart::generate(devart::kDefaultSeed);
    const auto sheets = engine->atlas().add(std::vector<Image>{art.terrain, art.character});
    REQUIRE(sheets[0].has_value());
    REQUIRE(sheets[1].has_value());
    REQUIRE(engine->atlas().setMaterial(*sheets[0],
                                        obskur::render::materialFromNormalMap(art.terrainNormal)));
    REQUIRE(engine->atlas().setMaterial(
        *sheets[1], obskur::render::materialFromNormalMap(art.characterNormal)));
    const char* const names[] = {"top_grass_0",        "top_dirt_0",         "top_stone_0",
                                 "cliff_south_left",   "cliff_south_middle", "cliff_south_right",
                                 "cliff_south_single", "cliff_east_left",    "cliff_east_middle",
                                 "cliff_east_right",   "cliff_east_single",  "ramp_n"};
    std::vector<AtlasRegion> tiles;
    for (const char* name : names) {
        const devart::TerrainTile* t = devart::findTerrainTile(art, name);
        REQUIRE(t != nullptr);
        tiles.push_back(sub(*sheets[0], t->pos, t->size));
    }
    obskur::world::TerrainStyle style;
    style.tops = {{0}, {1}, {2}};
    for (int i = 0; i < 4; ++i) {
        style.southCliff[i] = TileId(3 + i);
        style.eastCliff[i] = TileId(7 + i);
    }
    style.ramp[0] = 11;
    TileMap map({.size = {8, 8}});
    map.fillLevel({2, 1}, {4, 3}, 1);
    map.fillTerrain({3, 1}, {2, 2}, 2);
    map.setShape({3, 4}, CellShape::RampN);
    map.setTerrain({3, 4}, 1);
    engine->setTerrain(map, style, tiles);

    // A devart character (normal-mapped), a plain hero (the billboard default) and the lantern.
    const glm::ivec2 frame = devart::kCharacterFrame;
    engine->debugSprites().push_back(obskur::billboardSprite(
        {40.0f, 104.0f, 0.0f}, {frame.x / 2, frame.y - 1}, sub(*sheets[1], {0, 0}, frame)));
    const auto hero = engine->atlas().add(obskur::test::tiles::makeHero({220, 60, 60, 255}));
    REQUIRE(hero.has_value());
    engine->debugSprites().push_back(
        obskur::billboardSprite({104.0f, 104.0f, 0.0f}, {8, 23}, *hero));
    Image glow;
    const Image post = lantern(&glow);
    const auto lamp = engine->atlas().add(post);
    REQUIRE(lamp.has_value());
    REQUIRE(engine->atlas().setEmissive(*lamp, glow));
    engine->debugSprites().push_back(
        obskur::billboardSprite({72.0f, 120.0f, 0.0f}, {4, 19}, *lamp));

    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const Image n = engine->gbuffer().read(1);
    const Image e = engine->gbuffer().read(2);
    const auto gn =
        obskur::test::checkGolden("gbuffer_normal", n, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(gn.passed, gn.message);
    const auto ge =
        obskur::test::checkGolden("gbuffer_emissive", e, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(ge.passed, ge.message);

    const glm::ivec2 origin = engine->cameraView().origin;
    const auto px = [&](const Image& image, glm::vec3 world) {
        const glm::vec2 s = obskur::project(world);
        return image.at(int(std::floor(s.x)) - origin.x, int(std::floor(s.y)) - origin.y);
    };
    // The sky keeps the cleared default normal and no emissive.
    CHECK(n.at(0, 0) == glm::u8vec4(128, 128, 255, 0));
    CHECK(e.at(0, 0) == glm::u8vec4(0, 0, 0, 0));
    // The plain hero's body: the billboard default.
    CHECK(px(n, {104.0f, 104.0f, 10.0f}) ==
          encoded(obskur::render::defaultNormal(obskur::billboardPlane(104.0f, 104.0f))));
    // The lantern's glass glows; its cap shines.
    CHECK(px(e, {72.0f, 120.0f, 14.0f}) == glm::u8vec4(kGlow.r, kGlow.g, kGlow.b, 0));
    CHECK(px(n, {72.0f, 120.0f, 19.0f}).a == 220);
    // The glow adds to the lit glass in the final frame.
    const glm::u8vec4 lit = px(engine->lastTarget(), {72.0f, 120.0f, 14.0f});
    CHECK(lit.r == 255);
    CHECK(lit.g > kGlass.g);
}
