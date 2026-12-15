#pragma once

// A small scene for the lighting tests (roadmap M5.2, M5.3): devart terrain with a plateau, its
// south and east faces and a ramp, a normal-mapped devart character, a plain hero (no normal
// map: the billboard default) and a lantern whose glass glows and whose cap shines.

#include "render_fixture.hpp"
#include "terrain_tiles.hpp"

#include "render/atlas.hpp"
#include "sim/world/tile_map.hpp"
#include "tools/devart/devart.hpp"

#include <doctest/doctest.h>

#include <vector>

namespace obskur::test::lit {

using obskur::assets::Image;
using obskur::render::AtlasRegion;
using obskur::world::CellShape;
using obskur::world::TileId;
using obskur::world::TileMap;
namespace devart = obskur::devart;

inline AtlasRegion sub(const AtlasRegion& sheet, glm::ivec2 pos, glm::ivec2 size) {
    AtlasRegion r = sheet;
    r.pos += pos;
    r.size = r.capacity = size;
    return r;
}

// A lantern on a post: the glass glows (emissive), the metal cap shines (specular).
constexpr glm::u8vec4 kPost{70, 60, 55, 255};
constexpr glm::u8vec4 kGlass{200, 170, 90, 255};
constexpr glm::u8vec4 kGlow{255, 190, 80, 255};
inline Image lantern(Image* emissive) {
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

// The camera top-left that frames the scene in the default render-test target.
inline constexpr glm::vec2 kCameraTopLeft{-160.0f, -40.0f};
// Where things stand.
inline constexpr glm::vec3 kCharacterFoot{40.0f, 104.0f, 0.0f};
inline constexpr glm::vec3 kHeroFoot{104.0f, 104.0f, 0.0f};
inline constexpr glm::vec3 kLanternFoot{72.0f, 120.0f, 0.0f};

inline void build(Engine& engine) {
    Engine* const e = &engine;
    // The devart terrain and character with their analytic normal maps.
    const devart::Output art = devart::generate(devart::kDefaultSeed);
    const auto sheets = e->atlas().add(std::vector<Image>{art.terrain, art.character});
    REQUIRE(sheets[0].has_value());
    REQUIRE(sheets[1].has_value());
    REQUIRE(e->atlas().setMaterial(*sheets[0],
                                   obskur::render::materialFromNormalMap(art.terrainNormal)));
    REQUIRE(e->atlas().setMaterial(*sheets[1],
                                   obskur::render::materialFromNormalMap(art.characterNormal)));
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
    e->setTerrain(map, style, tiles);

    // A devart character (normal-mapped), a plain hero (the billboard default) and the lantern.
    const glm::ivec2 frame = devart::kCharacterFrame;
    e->debugSprites().push_back(obskur::billboardSprite(kCharacterFoot, {frame.x / 2, frame.y - 1},
                                                        sub(*sheets[1], {0, 0}, frame)));
    const auto hero = e->atlas().add(obskur::test::tiles::makeHero({220, 60, 60, 255}));
    REQUIRE(hero.has_value());
    e->debugSprites().push_back(obskur::billboardSprite(kHeroFoot, {8, 23}, *hero));
    Image glow;
    const Image post = lantern(&glow);
    const auto lamp = e->atlas().add(post);
    REQUIRE(lamp.has_value());
    REQUIRE(e->atlas().setEmissive(*lamp, glow));
    e->debugSprites().push_back(obskur::billboardSprite(kLanternFoot, {4, 19}, *lamp));
}

} // namespace obskur::test::lit
