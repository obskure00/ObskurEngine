// Water and reflections (roadmap M8.5, ARCHITECTURE.md §11): water tiles carry the water flag
// from Tiled through the chunk quads, and reflective billboards get a reflection quad that
// covers every row they can mirror to.

#include "render/extract.hpp"
#include "render/terrain_quads.hpp"
#include "sim/scene/map_loader.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_geometry.hpp"
#include "sim/world/tiled_map.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

using namespace obskur;
using render::AtlasRegion;
using render::Layer;
using render::RenderList;

namespace {

AtlasRegion region(int w, int h) {
    AtlasRegion r;
    r.size = r.capacity = {w, h};
    return r;
}

} // namespace

TEST_CASE("water: the Tiled property marks a tile, and its chunk quads carry the flag") {
    world::TiledMap tiled;
    tiled.tiles.resize(2);
    world::Property water;
    water.name = "water";
    water.type = "bool";
    water.flag = true;
    tiled.tiles[1].properties.push_back(water);
    const world::TerrainStyle fromTiled = scene::terrainStyleOf(tiled);
    REQUIRE(fromTiled.draw(1) != nullptr);
    CHECK_FALSE(fromTiled.draw(0)->water);
    CHECK(fromTiled.draw(1)->water);

    world::TerrainStyle style;
    style.tops = {{0}, {1}};
    style.tiles.resize(2);
    style.tiles[1].water = true;
    world::TileMap map({.size = {4, 4}});
    map.fillTerrain({0, 2}, {4, 2}, 1); // the south half is water
    const world::ChunkGeometry g = world::buildChunkGeometry(map, {0, 0}, style);
    int wet = 0;
    for (const world::TerrainQuad& q : g.quads) {
        CHECK(q.water == (q.cell.y >= 2));
        wet += q.water ? 1 : 0;
    }
    CHECK(wet == 8);
    const std::vector<AtlasRegion> tiles{region(32, 16), region(32, 16)};
    std::vector<render::QuadInstance> quads;
    render::appendTerrainQuads(g, tiles, {0, 0}, quads);
    REQUIRE(quads.size() == g.quads.size());
    for (std::size_t i = 0; i < quads.size(); ++i) {
        CHECK(((quads[i].flags & render::kFlagWater) != 0) == g.quads[i].water);
    }
}

TEST_CASE("reflections: a reflective billboard gets a quad over every row it can mirror to") {
    scene::Scene s;
    scene::Environment& env = s.environment();
    env.reflectDepth = 10.0f;
    env.rippleAmplitude = 1.5f;
    const std::vector<AtlasRegion> images{region(16, 24)};
    const auto hero = s.spawn({20.0f, 30.0f, 4.0f});
    s.registry().emplace<scene::Sprite>(
        hero, scene::Sprite{.pivot = {8, 23}, .flip = render::FlipX, .reflect = true});
    const auto plain = s.spawn({40.0f, 30.0f, 0.0f});
    s.registry().emplace<scene::Sprite>(plain, scene::Sprite{.pivot = {8, 23}});

    FrameArena arena;
    RenderList list;
    const render::ExtractDesc desc{.origin = {-100, -100}, .target = {200, 200}, .images = images};
    const auto stats = render::extract(s, desc, arena, list);
    CHECK(stats.reflections == 1u);
    CHECK(list.quads(Layer::Opaque).size() == 2u);
    REQUIRE(list.quads(Layer::Reflection).size() == 1u);
    const render::QuadInstance& q = list.quads(Layer::Reflection)[0];
    const glm::ivec2 at = render::billboardSpritePos({20.0f, 30.0f, 4.0f}, {8, 23}) - desc.origin;
    const int footRow = at.y + 23;
    // Padded by the ripple (2 pixels) on both sides.
    CHECK(q.rect[0] == at.x - 2);
    CHECK(q.rect[2] == 16 + 4);
    // From the mirror of the top row with the water at the foot (row footRow + 1 … + 24) down
    // to the mirror of the foot row with the water reflectDepth below (2·10 rows further).
    CHECK(q.rect[1] == footRow + 1);
    CHECK(q.rect[3] == 24 + 20);
    CHECK(q.plane[0] == 4.0f);
    CHECK(q.plane[1] == float(footRow));
    CHECK(q.plane[2] == float(at.y));
    CHECK(q.glow == 2);
    CHECK((q.uv[2] & render::kUvFlipBit) != 0); // mirrored left to right like the sprite
    CHECK((q.uv[2] & render::kUvSizeMask) == 16);
    CHECK((q.uv[3] & render::kUvFlipBit) == 0);

    // Off: no reflection quads.
    env.reflectStrength = 0.0f;
    list.clear();
    arena.reset();
    CHECK(render::extract(s, desc, arena, list).reflections == 0u);
    CHECK(list.quads(Layer::Reflection).empty());
}

TEST_CASE("reflections: one whose rows are all off screen is culled with its sprite visible") {
    scene::Scene s;
    s.environment().reflectDepth = 0.0f;
    s.environment().rippleAmplitude = 0.0f;
    const std::vector<AtlasRegion> images{region(8, 8)};
    const auto e = s.spawn({0.0f, 0.0f, 0.0f});
    s.registry().emplace<scene::Sprite>(e, scene::Sprite{.pivot = {4, 7}, .reflect = true});
    FrameArena arena;
    RenderList list;
    // The sprite's rows are the last 8 of the target; its reflection would be below it.
    const glm::ivec2 top = render::billboardSpritePos({0.0f, 0.0f, 0.0f}, {4, 7});
    const render::ExtractDesc desc{
        .origin = {top.x - 4, top.y - 2}, .target = {16, 10}, .images = images};
    const auto stats = render::extract(s, desc, arena, list);
    CHECK(list.quads(Layer::Opaque).size() == 1u);
    CHECK(stats.reflections == 0u);
}
