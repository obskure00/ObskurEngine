#include "sim/world/tiled_map.hpp"

#include "sim/anim/animator.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/map_loader.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <limits>
#include <string>

using namespace obskur;
using namespace obskur::world;

namespace {

const std::filesystem::path kFixtures =
    std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" / "fixtures";

struct Loaded {
    assets::AssetManager assets{{.workers = 0}};
    assets::Handle<TiledMap> map;
    explicit Loaded(std::string_view path) {
        REQUIRE(assets.vfs().mount(kFixtures));
        map = assets.loadNow<TiledMap>(path);
        REQUIRE(map.ready());
    }
};

// Tile ids in the fixture maps: heights 0–5, tops 6–10, cliffs 11–18, props 19–21.
constexpr TileId kTops = 6, kCliffs = 11, kTorch = 19, kRug = 21;

} // namespace

TEST_CASE("Tiled: clipped frames never bleed into adjacent animation frames") {
    TiledMap map;
    assets::Image image(3, 2);
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 3; ++x) image.set(x, y, glm::u8vec4(x + 1, y + 1, 200, 255));
    }
    map.images.emplace_back("strip", image);
    map.tiles.resize(4);
    for (auto& tile : map.tiles) {
        tile.size = {3, 2};
        tile.image = "strip";
    }
    map.tiles[0].animation = {{.tile = 1}, {.tile = 2}, {.tile = 3}};
    map.tiles[1].pos = {-1, -1};
    map.tiles[2].pos = {2, 1};
    map.tiles[3].pos = {-3, 0};
    assets::Image expected(9, 2);
    expected.set(1, 1, image.at(0, 0));
    expected.set(2, 1, image.at(1, 0));
    expected.set(3, 0, image.at(2, 1));
    CHECK(scene::tileImage(map, 0) == expected);
    map.tiles[0].animation.clear();
    CHECK(scene::tileImage(map, 0) == image);
    map.images.clear();
    CHECK(scene::tileImage(map, 0) == assets::Image(3, 2));
}

TEST_CASE("Tiled: animated strip width is checked before multiplying") {
    TiledMap map;
    map.tiles.resize(1);
    map.tiles[0].size = {std::numeric_limits<int>::max() / 2 + 1, 1};
    map.tiles[0].animation = {{.tile = 0}, {.tile = 0}};
    CHECK(scene::tileImage(map, 0).empty());
}

TEST_CASE("Tiled: a map, its external tilesets and images are read") {
    Loaded l("tiled/two_level.tmj");
    const TiledMap& m = *l.map;
    CHECK(m.path == "tiled/two_level.tmj");
    CHECK(m.size == glm::ivec2(10, 10));
    CHECK(m.tileSize == 16);
    CHECK(m.levelHeight == 16);
    CHECK(m.tiles.size() == 19);
    CHECK(m.images.size() == 3);
    CHECK(m.tiles[kTops + 1].image == "tops.png");
    CHECK(m.tiles[kTops + 1].pos == glm::ivec2(32, 0));
    CHECK(m.tiles[kTops + 1].size == glm::ivec2(32, 16));
    CHECK(m.tiles[kCliffs + 5].pos == glm::ivec2(80, 0));
    CHECK(propertyText(m.tiles[kCliffs + 5].properties, "style") == "eastCliff:middle");
    REQUIRE(m.layers("Height").size() == 1);
    // The asset depends on its tilesets and their images (hot reload).
    CHECK(l.assets.files(l.map.id()).size() == 7);
}

TEST_CASE("Tiled: the height layer and tile styles build the M2 two-level map") {
    Loaded l("tiled/two_level.tmj");
    const BuiltMap built = buildTileMap(*l.map);
    // terrain_test.cpp's twoLevelMap(), cell by cell.
    TileMap expected({.size = {10, 10}});
    expected.fillTerrain({0, 7}, {10, 1}, 1);
    expected.fillLevel({2, 2}, {4, 4}, 1);
    expected.fillTerrain({2, 2}, {4, 4}, 3);
    expected.fillLevel({3, 3}, {2, 1}, 2);
    expected.fillTerrain({3, 3}, {2, 1}, 2);
    expected.setLevel({7, 2}, 3);
    expected.setTerrain({7, 2}, 2);
    expected.setLevel({7, 7}, kHole);
    for (int y = 0; y < 10; ++y) {
        for (int x = 0; x < 10; ++x) {
            CAPTURE(x);
            CAPTURE(y);
            CHECK(built.map.level({x, y}) == expected.level({x, y}));
            if (expected.level({x, y}) != kHole) {
                CHECK(built.map.terrain({x, y}) == expected.terrain({x, y}));
            }
            CHECK(built.map.shape({x, y}) == CellShape::Full);
        }
    }
    CHECK(built.colliders.empty());

    const TerrainStyle style = scene::terrainStyleOf(*l.map);
    REQUIRE(style.tops.size() == 4);
    CHECK(style.tops[0] == std::vector<TileId>{kTops, kTops + 1});
    CHECK(style.tops[1] == std::vector<TileId>{kTops + 2});
    CHECK(style.tops[2] == std::vector<TileId>{kTops + 3});
    CHECK(style.tops[3] == std::vector<TileId>{kTops + 4});
    for (int i = 0; i < 4; ++i) {
        CHECK(style.southCliff[i] == kCliffs + i);
        CHECK(style.eastCliff[i] == kCliffs + 4 + i);
    }
    CHECK(style.ramp[0] == kNoTile);
    const std::vector<TileId> drawn = scene::drawnTiles(*l.map, style);
    CHECK(drawn.size() == 13); // the tops and cliffs, not the height tiles
    CHECK(drawn.front() == kTops);
    const assets::Image moss = scene::tileImage(*l.map, kTops + 4);
    CHECK(moss.width == 32);
    CHECK(moss.height == 16);
}

TEST_CASE("Tiled: ground, decor, cliff faces, collision and tile animation") {
    Loaded l("tiled/features.tmj");
    const TiledMap& m = *l.map;
    const BuiltMap built = buildTileMap(m);
    CHECK(built.map.level({2, 1}) == 1);
    CHECK(built.map.topTile({0, 0}) == kTops + 2);
    CHECK(built.map.topTile({1, 0}) == kNoTile);
    CHECK(built.map.faceTile({2, 1}, true) == kCliffs + 3);
    CHECK(built.map.faceTile({2, 1}, false) == kNoTile);
    REQUIRE(built.map.decor().size() == 3);
    const DecorTile& rug = built.map.decor()[0];
    CHECK(rug.cell == glm::ivec2(2, 2));
    CHECK(rug.tile == kRug);
    CHECK(rug.surface == DecorSurface::Flat);
    const DecorTile& torch = built.map.decor()[1];
    CHECK(torch.cell == glm::ivec2(1, 1));
    CHECK(torch.surface == DecorSurface::Billboard);
    CHECK_FALSE(torch.flipX);
    CHECK(built.map.decor()[2].cell == glm::ivec2(0, 3));
    CHECK(built.map.decor()[2].flipX);

    // Two Collision objects, then the torches' per-tile rectangles.
    REQUIRE(m.colliders.size() == 2);
    const Collider& rect = m.colliders[0];
    CHECK(rect.objectId == 5);
    CHECK(rect.closed);
    CHECK(rect.zBottom == 0.0f);
    CHECK(rect.zTop == 8.0f);
    REQUIRE(rect.points.size() == 4);
    CHECK(rect.points[0] == glm::vec2(0, 48));
    CHECK(rect.points[2] == glm::vec2(16, 64));
    const Collider& line = m.colliders[1];
    CHECK_FALSE(line.closed);
    CHECK(line.zTop == 16.0f);
    CHECK(line.points.back() == glm::vec2(64, 32));
    REQUIRE(built.colliders.size() == 4);
    const Collider& torchShape = built.colliders[2];
    CHECK(torchShape.zBottom == 0.0f);
    CHECK(torchShape.zTop == 12.0f);
    REQUIRE(torchShape.points.size() == 4);
    // The torch image's bottom centre stands on its cell's centre (24, 24) through the tileset
    // offset (8, −8); its base rectangle (image pixels (6, 12)–(10, 16)) maps to the ground
    // diamond just north of it.
    CHECK(torchShape.points[0] == glm::vec2(19, 21));
    CHECK(torchShape.points[1] == glm::vec2(21, 19));
    CHECK(torchShape.points[2] == glm::vec2(25, 23));
    CHECK(torchShape.points[3] == glm::vec2(23, 25));
    CHECK(scene::colliderWalls(built.colliders).size() == 4 + 2 + 4 + 4);

    // The torch's two frames side by side, 200 ms each.
    const TerrainStyle style = scene::terrainStyleOf(m);
    REQUIRE(style.draw(kTorch) != nullptr);
    CHECK(style.draw(kTorch)->frames == 2);
    CHECK(style.draw(kTorch)->frameMs == 200);
    CHECK(style.draw(kTorch)->offset == glm::ivec2(8, -8));
    CHECK(style.draw(kRug)->frames == 1);
    const assets::Image strip = scene::tileImage(m, kTorch);
    CHECK(strip.width == 32);
    CHECK(strip.height == 16);
    CHECK(strip.at(7, 2) != strip.at(16 + 7, 2)); // the flame differs between the frames
    const std::vector<TileId> drawn = scene::drawnTiles(m, style);
    CHECK(std::find(drawn.begin(), drawn.end(), kTorch) != drawn.end());
}

TEST_CASE("Tiled: Entities objects spawn from prefabs with overrides and persistent ids") {
    Loaded l("tiled/features.tmj");
    const TiledMap& m = *l.map;
    REQUIRE(m.objectsIn("Entities").size() == 5);
    const MapObject* hero = m.object(1);
    REQUIRE(hero != nullptr);
    CHECK(hero->cls == "Hero");
    CHECK(hero->shape == ShapeKind::Point);
    CHECK(hero->pos == glm::vec3(8, 40, 0));
    CHECK(propertyText(hero->properties, "dialogue") == "intro");
    const MapObject* warp = m.object(3);
    REQUIRE(warp != nullptr);
    CHECK(warp->size == glm::vec2(16, 16));

    scene::Scene scene;
    BuiltMap built = buildTileMap(m);
    scene.setMap(built.map);
    const scene::MapInstance inst = scene::instantiateMap(
        scene, m, built.colliders, {.assets = &l.assets, .prefabFolder = "tiled/prefabs"});
    CHECK(inst.walls == 14);
    CHECK(scene.physics().staticSegmentCount(scene::kMapColliderGroup) == 14);
    // Two heroes; the Warp is stored only, "Nothing" has no prefab, the Spawn is a spawn point.
    REQUIRE(inst.entities.size() == 2);
    REQUIRE(inst.spawns.size() == 1);
    CHECK(inst.spawns[0].name == "from_door");
    CHECK(inst.spawns[0].pos == glm::vec3(40, 24, 16)); // on the block
    CHECK(inst.spawn("from_door") == &inst.spawns[0]);
    CHECK(inst.spawn("nowhere") == nullptr);
    // The Warp (M13.5): a 16 × 16 area at the origin to two_level.tmj beside this map.
    REQUIRE(inst.warps.size() == 1);
    const scene::Warp& w = inst.warps[0];
    CHECK(w.object == 3);
    CHECK(w.name == "door");
    CHECK(w.targetMap == "tiled/two_level.tmj");
    CHECK(w.targetSpawn.empty());
    CHECK(scene::insideWarp(w, {8.0f, 8.0f, 0.0f}));
    CHECK(scene::insideWarp(w, {15.0f, 1.0f, 6.0f}));
    CHECK_FALSE(scene::insideWarp(w, {17.0f, 8.0f, 0.0f}));
    CHECK_FALSE(scene::insideWarp(w, {8.0f, 8.0f, 30.0f})); // far above its ground
    CHECK(inst.info.displayName.empty());
    CHECK_FALSE(inst.info.indoor);
    auto& reg = scene.registry();
    const entt::entity a = inst.entities[0];
    const entt::entity b = inst.entities[1];
    CHECK(reg.get<scene::PersistentId>(a).object == 1);
    CHECK(reg.get<scene::PersistentId>(b).object == 2);
    CHECK(reg.get<scene::PersistentId>(a).map == scene::mapIdOf("tiled/features.tmj"));
    CHECK(reg.get<scene::Transform>(a).z == 0.0f);
    CHECK(reg.get<scene::Transform>(b).z == 16.0f); // on the block
    CHECK(reg.get<physics::Body>(a).radius == 3.0f); // the class property override
    CHECK(reg.get<physics::Body>(a).height == 20.0f);
    CHECK(reg.get<physics::Body>(b).radius == 4.0f);
    CHECK(reg.get<anim::Animator>(a).clip == "idle"); // "Animator.clip"
    CHECK(reg.get<anim::Animator>(b).clip == "walk");
    CHECK(reg.get<scene::Sprite>(a).pivot == glm::ivec2(8, 23));
    CHECK(reg.all_of<scene::PlayerControl>(a));
    // The prefab (shared) and the hero's sheet are held by the instance.
    l.assets.waitAll();
    CHECK(l.assets.state(reg.get<anim::Animator>(a).sheet) == assets::AssetState::Ready);
    CHECK(inst.handles.size() == 3);
}

TEST_CASE("Tiled: map metadata and fast-travel locations (M13.5)") {
    Loaded l("tiled/warp_b.tmj");
    const scene::MapInfo info = scene::mapInfoOf(*l.map);
    CHECK(info.displayName == "map.cellar");
    CHECK(info.music == "music/cellar.ogg");
    CHECK(info.ambience.empty());
    CHECK(info.indoor);

    Loaded a("tiled/warp_a.tmj");
    scene::Scene scene;
    BuiltMap built = buildTileMap(*a.map);
    scene.setMap(built.map);
    const scene::MapInstance inst = scene::instantiateMap(
        scene, *a.map, built.colliders, {.assets = &a.assets, .prefabFolder = "tiled/prefabs"});
    CHECK(inst.info.displayName == "map.yard");
    REQUIRE(inst.spawns.size() == 2);
    CHECK(inst.spawns[0].location == "loc.yard");
    CHECK(inst.spawns[1].location.empty());
    REQUIRE(inst.warps.size() == 1);
    CHECK(inst.warps[0].targetMap == "tiled/warp_b.tmj");
    CHECK(inst.warps[0].targetSpawn == "from_a");
    CHECK(inst.entities.size() == 1); // the chest
}

TEST_CASE("Tiled: cliff rules from tile styles, most specific first") {
    TiledMap m;
    m.path = "rules.tmj";
    const auto tileWith = [&](std::string style) {
        TileInfo t;
        t.size = {16, 24};
        Property p;
        p.name = "style";
        p.text = std::move(style);
        t.properties.push_back(p);
        m.tiles.push_back(t);
    };
    tileWith("southCliff:middle"); // 0: the plain middle tile
    tileWith("southCliff:any/bottom"); // 1: bottom rows
    tileWith("southCliff:any/bottom"); // 2: a variant of the same rule
    tileWith("eastCliff:left/top/3"); // 3: the most specific
    tileWith("southCliff:left/nowhere"); // 4: rejected (logged)
    const TerrainStyle style = scene::terrainStyleOf(m);
    CHECK(style.southCliff[1] == 0);
    REQUIRE(style.cliffRules.size() == 2);
    CHECK_FALSE(style.cliffRules[0].south);
    CHECK(style.cliffRules[0].edge == 0);
    CHECK(style.cliffRules[0].row == CliffRow::Top);
    CHECK(style.cliffRules[0].terrain == 3);
    CHECK(style.cliffRules[1].south);
    CHECK(style.cliffRules[1].edge == -1);
    CHECK(style.cliffRules[1].row == CliffRow::Bottom);
    CHECK(style.cliffRules[1].tiles == std::vector<TileId>{1, 2});
    const std::vector<TileId> drawn = scene::drawnTiles(m, style);
    CHECK(drawn == std::vector<TileId>{0, 1, 2, 3});
}

TEST_CASE("Tiled: Segment polylines become segment props, one per edge, with colliders") {
    assets::AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(kFixtures));
    TiledMap m;
    m.path = "tiled/fence.tmj";
    m.size = {10, 10};
    MapObject fence;
    fence.id = 7;
    fence.cls = "Fence";
    fence.shape = ShapeKind::Polyline;
    fence.layerClass = "Segment";
    fence.points = {{40, 72}, {88, 48}, {120, 32}};
    m.objects.push_back(fence);
    scene::Scene scene;
    scene.setMap(TileMap({.size = {10, 10}}));
    const scene::MapInstance inst =
        scene::instantiateMap(scene, m, {}, {.assets = &assets, .prefabFolder = "tiled/prefabs"});
    REQUIRE(inst.entities.size() == 2);
    auto& reg = scene.registry();
    const auto& t0 = reg.get<scene::Transform>(inst.entities[0]);
    CHECK(glm::vec2(t0.x, t0.y) == glm::vec2(40, 72));
    CHECK(reg.get<scene::SegmentProp>(inst.entities[0]).b == glm::vec2(48, -24));
    CHECK(reg.get<scene::SegmentProp>(inst.entities[1]).b == glm::vec2(32, -16));
    CHECK(reg.get<scene::SegmentProp>(inst.entities[1]).height == 12.0f);
    CHECK(reg.get<scene::Sprite>(inst.entities[1]).kind == scene::SpriteKind::Segment);
    CHECK(reg.get<scene::PersistentId>(inst.entities[1]).object == 7);
    CHECK(scene.physics().staticSegmentCount(scene::segmentGroup(inst.entities[0])) == 1);
}

TEST_CASE("terrain transitions: all eight-neighbour configurations in the meadow palette") {
    Loaded loaded("meadow/meadow.tmj");
    const auto style = scene::terrainStyleOf(*loaded.map);
    REQUIRE(style.transitions.size() == 3 * 46);
    const auto packed = scene::drawnTiles(*loaded.map, style);
    CHECK(packed.size() == 6 + 3 * 46);
    const glm::ivec2 centre{1, 1};
    constexpr glm::ivec2 around[] = {{0, -1}, {1, 0}, {0, 1},  {-1, 0},
                                     {1, -1}, {1, 1}, {-1, 1}, {-1, -1}};
    for (std::uint8_t from = 0; from < 3; ++from) {
        TileMap map({.size = {3, 3}, .chunkSize = 1});
        map.setTerrain(centre, from);
        for (unsigned bits = 0; bits < 256; ++bits) {
            CAPTURE(bits);
            for (int i = 0; i < 8; ++i)
                map.setTerrain(centre + around[i],
                               static_cast<std::uint8_t>(from + ((bits >> i) & 1u)));
            const auto g = buildChunkGeometry(map, centre, style);
            REQUIRE(g.quads.size() == 1);
            const auto id = g.quads.front().tile;
            REQUIRE(id < loaded.map->tiles.size());
            const auto text = propertyText(loaded.map->tiles[id].properties, "style");
            if (bits == 0) {
                CHECK(text == "top:" + std::to_string(from));
                continue;
            }
            const unsigned edges = bits & 15u;
            unsigned corners = bits >> 4;
            if (edges & 1u) corners &= ~9u;
            if (edges & 2u) corners &= ~3u;
            if (edges & 4u) corners &= ~6u;
            if (edges & 8u) corners &= ~12u;
            CHECK(text == "blend:" + std::to_string(from) + "/" + std::to_string(from + 1) + "/" +
                              std::to_string(edges) + "/" + std::to_string(corners));
        }
    }
}

TEST_CASE(
    "terrain transitions: malformed entries are isolated and invalid weights default to one") {
    TiledMap tiled;
    for (auto text : {"top:99999999999999999999", "blend:0/1/1", "blend:0/1/1/0/", "blend:0/1/1/0x",
                      "blend:0/1/1/1", "blend:0/1/1/8", "blend:0/1/0/0", "blend:0/1/0/16",
                      "blend:0/1/16/0", "blend:0/256/2/0", "blend:0/0/2/0", "blend:0//2/0",
                      "blend:-1/1/2/0", "blend:0/1/2/0,top:0", "blend:0/1/2/0"}) {
        auto& t = tiled.tiles.emplace_back();
        t.properties.push_back(
            {.name = "style", .type = "string", .propertyType = {}, .text = text, .members = {}});
    }
    for (double v : {-1.0, 0.0, 1.5, 65536.0, 65535.0}) {
        auto& t = tiled.tiles.emplace_back();
        t.properties.push_back({.name = "topWeight",
                                .type = "int",
                                .propertyType = {},
                                .text = {},
                                .number = v,
                                .members = {}});
    }
    tiled.tiles.front().properties.push_back({.name = "topWeight",
                                              .type = "float",
                                              .propertyType = {},
                                              .text = {},
                                              .number = 2,
                                              .members = {}});
    const auto style = scene::terrainStyleOf(tiled);
    REQUIRE(style.tops.size() == 1);
    CHECK(style.tops.front() == std::vector<TileId>{13});
    REQUIRE(style.transitions.size() == 1);
    const std::vector<TileId> expected{13, 14};
    CHECK(style.transitions.front().tiles == expected);
    for (std::size_t i = 0; i + 1 < style.tiles.size(); ++i) CHECK(style.tiles[i].topWeight == 1);
    CHECK(style.tiles.back().topWeight == 65535);
}

TEST_CASE("detail brushes: masks are floor-local and decals cannot introduce collision") {
    Loaded loaded("meadow/details.tmj");
    auto m = *loaded.map;
    auto& height = m.tileLayers.at(0);
    auto& mask = m.tileLayers.at(3);
    auto& decal = m.tileLayers.at(4);
    REQUIRE(decal.cls == "Decor");
    REQUIRE(mask.cls == "DetailExclude");
    const auto first = std::size_t(34 * 48 + 33);
    const auto tile = decal.cells.at(first);
    REQUIRE(tile != kNoTile);
    m.tiles.at(tile).collision.emplace_back().size = {4, 4};
    const auto base = buildTileMap(m);
    CHECK(base.colliders.empty());
    REQUIRE(base.map.decor().size() == 3);
    mask.cells.at(first) = 0;
    const auto masked = buildTileMap(m);
    CHECK(masked.map.decor().size() == 2);
    for (const auto& c : masked.map.cover()) CHECK(c.cell != glm::ivec2(33, 34));
    m.floors = 2;
    mask.floor = 1;
    CHECK(buildTileMap(m).map.decor() == base.map.decor());
    CHECK(buildTileMap(m).map.cover().size() > base.map.cover().size());
    height.cells.at(first) = 0;
    auto& shape = m.tiles[0].properties.emplace_back();
    shape.name = "shape";
    shape.type = "string";
    shape.text = "rampN";
    CHECK(buildTileMap(m).map.decor().empty());
    m.tiles[0].properties.pop_back();
    auto& hole = m.tiles[0].properties.emplace_back();
    hole.name = "hole";
    hole.type = "bool";
    hole.flag = true;
    CHECK(buildTileMap(m).map.decor().empty());
    m.tiles[0].properties.pop_back();
    // Ordinary Decor keeps its collision and bypasses the exclusion mask.
    mask.floor = 0;
    decal.properties.clear();
    const auto ordinary = buildTileMap(m);
    CHECK(ordinary.map.decor().size() == 3);
    CHECK(ordinary.colliders.size() == 3);
}

TEST_CASE("detail brushes: seeded cluster density, malformed inputs and legacy scatter") {
    Loaded loaded("meadow/details.tmj");
    auto m = *loaded.map;
    auto& cover = m.tileLayers.at(2);
    REQUIRE(cover.cls == "GroundCover");
    const auto base = buildTileMap(m);
    REQUIRE_FALSE(base.map.cover().empty());
    auto& seed = m.properties.emplace_back();
    seed.name = "coverSeed";
    seed.type = "int";
    seed.number = 13;
    const auto changed = buildTileMap(m);
    CHECK(changed.map.cover() != base.map.cover());
    CHECK(changed.map.cover() == buildTileMap(m).map.cover());
    seed.number = -1;
    CHECK(buildTileMap(m).map.cover() == base.map.cover());
    CHECK(scene::terrainStyleOf(m).coverSeed == 0);
    auto& span = cover.properties.at(3);
    REQUIRE(span.name == "clusterSize");
    span.number = 33;
    CHECK(buildTileMap(m).map.cover().empty());
    span.number = 2.5;
    CHECK(buildTileMap(m).map.cover().empty());
    span.number = 0;
    const auto first = std::size_t(34 * 48 + 33);
    const auto tile = cover.cells.at(first);
    auto& weight = m.tiles.at(tile).properties.at(0);
    weight.number = 40;
    const auto capped = buildTileMap(m);
    REQUIRE_FALSE(capped.map.cover().empty());
    CHECK(std::ranges::max(capped.map.cover(), {}, &CoverCell::density).density == 64);
    weight.number = 0;
    const auto sparse = buildTileMap(m);
    for (const auto& c : sparse.map.cover()) CHECK(c.cell.x < 26);
    weight.number = 1;
    cover.properties.erase(cover.properties.begin());
    const auto legacy = buildTileMap(m);
    CHECK(legacy.map.cover().size() == 24 * 24);
}
