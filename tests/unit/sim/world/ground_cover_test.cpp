// Ground cover (roadmap M8.3, ARCHITECTURE.md §11, §13.1): the seeded scatter, and GroundCover
// layers with their item sets read from Tiled.

#include "render/quad.hpp"
#include "render/terrain_quads.hpp"
#include "sim/scene/map_loader.hpp"
#include "sim/world/terrain_geometry.hpp"
#include "sim/world/tiled_map.hpp"

#include <doctest/doctest.h>

#include <map>
#include <string>
#include <vector>

using namespace obskur;
using namespace obskur::world;

namespace {

TerrainStyle coverStyle() {
    TerrainStyle style;
    style.tiles.resize(3);
    style.tiles[1].size = {5, 8};
    style.tiles[2].size = {3, 6};
    style.coverSets = {{.items = {{.tile = 1, .weight = 3.0f, .sway = 0.5f, .bend = 3.0f},
                                  {.tile = 2, .weight = 1.0f, .sway = 0.75f, .bend = 2.0f}}}};
    return style;
}

std::vector<TerrainQuad> coverOf(const ChunkGeometry& g) {
    std::vector<TerrainQuad> out;
    for (const TerrainQuad& q : g.quads)
        if (q.tile == 1 || q.tile == 2) out.push_back(q);
    return out;
}

} // namespace

TEST_CASE("ground cover: a seeded scatter, per cell, by weight and density") {
    TileMap map({.size = {16, 16}, .chunkSize = 16});
    map.fillLevel({8, 0}, {8, 16}, 1);
    map.setLevel({3, 3}, kHole);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x)
            map.addCover({.cell = {x, y}, .floor = 0, .set = 0, .density = x < 4 ? 3.0f : 0.5f});
    const TerrainStyle style = coverStyle();
    const ChunkGeometry a = buildChunkGeometry(map, {0, 0}, style);
    const ChunkGeometry b = buildChunkGeometry(map, {0, 0}, style);
    CHECK(a.quads == b.quads); // the same layout every time
    const std::vector<TerrainQuad> cover = coverOf(a);

    std::map<std::pair<int, int>, int> perCell;
    int tufts = 0, flowers = 0;
    for (const TerrainQuad& q : cover) {
        ++perCell[{q.cell.x, q.cell.y}];
        CHECK(q.surface == TerrainSurface::Billboard);
        (q.tile == 1 ? tufts : flowers) += 1;
        CHECK(q.sway == (q.tile == 1 ? 0.5f : 0.75f));
        CHECK(q.bend == (q.tile == 1 ? 3.0f : 2.0f));
        // On the surface of its cell: the foot row's nearness plane at its level.
        const float z = q.cell.x >= 8 ? 16.0f : 0.0f;
        const float footRow = float(q.pos.y + q.size.y); // one row under the bottom texel
        const float sx = float(q.pos.x + q.size.x / 2);
        // x + y of the foot from its projection: (x + y) / 2 − z = row.
        const float sum = 2.0f * (footRow + z);
        const float x = (sum + sx) / 2.0f, y = (sum - sx) / 2.0f;
        CHECK(x >= float(q.cell.x) * 16.0f - 2.0f);
        CHECK(x <= float(q.cell.x + 1) * 16.0f + 2.0f);
        CHECK(y >= float(q.cell.y) * 16.0f - 2.0f);
        CHECK(y <= float(q.cell.y + 1) * 16.0f + 2.0f);
    }
    // Density 3: exactly three in each dense cell, none in the hole.
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 4; ++x) CHECK(perCell[{x, y}] == ((x == 3 && y == 3) ? 0 : 3));
    // Density 0.5: about half the sparse cells hold one.
    int sparse = 0;
    for (int y = 0; y < 16; ++y)
        for (int x = 4; x < 16; ++x) {
            CHECK(perCell[{x, y}] <= 1);
            sparse += perCell[{x, y}];
        }
    CHECK(sparse > 70);
    CHECK(sparse < 122);
    // Weights 3 : 1.
    CHECK(tufts > 2 * flowers);
    CHECK(flowers > 0);

    // Another seed, another meadow.
    TerrainStyle other = style;
    other.coverSeed = 99;
    CHECK(coverOf(buildChunkGeometry(map, {0, 0}, other)) != cover);
}

TEST_CASE("ground cover: chunks carry the sway and bend bits, padded for the lean") {
    TileMap map({.size = {2, 2}});
    map.addCover({.cell = {0, 0}, .floor = 0, .set = 0, .density = 2.0f});
    const ChunkGeometry g = buildChunkGeometry(map, {0, 0}, coverStyle());
    render::AtlasRegion tuft, flower;
    tuft.size = tuft.capacity = {5, 8};
    flower.size = flower.capacity = {3, 6};
    const std::vector<render::AtlasRegion> tiles{{}, tuft, flower};
    std::vector<render::QuadInstance> quads;
    render::appendTerrainQuads(g, tiles, {0, 0}, quads);
    REQUIRE(quads.size() == 2u);
    for (std::size_t i = 0; i < quads.size(); ++i) {
        const auto& q = quads[i];
        const TerrainQuad& t = g.quads[i];
        CHECK((q.flags & render::kFlagWindSway) != 0u);
        CHECK(render::swayLean(q.flags) == t.sway);
        CHECK(render::bendOf(q.flags) == t.bend);
        const int pad = static_cast<int>(std::ceil(t.sway * 4.0f + t.bend));
        CHECK(q.rect[0] == t.pos.x - pad);
        CHECK(q.rect[2] == t.size.x + 2 * pad);
        CHECK(render::uvSize(q) == t.size);
    }
}

TEST_CASE("Tiled: GroundCover layers read their item set and paint cover cells") {
    // A 4×4 map: a GroundCover layer painted with a brush tile (density 2 on one tile) whose
    // `set` is a tileset of two items.
    const std::string map = R"({
      "type": "map", "orientation": "isometric", "infinite": false,
      "width": 4, "height": 4, "tilewidth": 32, "tileheight": 16,
      "properties": [{"name": "coverSeed", "type": "int", "value": 5}],
      "tilesets": [{"firstgid": 1, "name": "brush", "tilewidth": 32, "tileheight": 16,
                    "tilecount": 2, "columns": 2, "image": "brush.png",
                    "imagewidth": 64, "imageheight": 16,
                    "tiles": [{"id": 1, "properties": [{"name": "density", "type": "float",
                                                       "value": 2.0}]}]}],
      "layers": [{"type": "tilelayer", "name": "grass", "class": "GroundCover",
                  "width": 4, "height": 4,
                  "properties": [{"name": "set", "type": "file", "value": "../cover/meadow.tsj"},
                                 {"name": "density", "type": "float", "value": 1.5}],
                  "data": [1,0,0,0, 0,2,0,0, 0,0,0,0, 0,0,0,0]}]
    })";
    const std::string set = R"({
      "name": "meadow", "tilewidth": 8, "tileheight": 8, "tilecount": 2, "columns": 2,
      "image": "items.png", "imagewidth": 16, "imageheight": 8,
      "tiles": [{"id": 0, "properties": [{"name": "weight", "type": "float", "value": 4},
                                         {"name": "bend", "type": "float", "value": 2}]},
                {"id": 1, "properties": [{"name": "sway", "type": "float", "value": 0}]}]
    })";
    const auto png = [](int w, int h) {
        return *assets::encodePng(assets::Image(w, h, {90, 200, 60, 255}));
    };
    std::map<std::string, std::vector<std::uint8_t>> files{
        {"brush.png", png(64, 16)},
        {"../cover/meadow.tsj", std::vector<std::uint8_t>(set.begin(), set.end())},
        {"../cover/items.png", png(16, 8)}};
    const auto parsed = parseTiledMap(map, "maps/meadow.tmj", [&](std::string_view path) {
        const auto it = files.find(std::string(path));
        return it == files.end() ? std::nullopt
                                 : std::optional<std::vector<std::uint8_t>>(it->second);
    });
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->coverSets.size() == 1u);
    const CoverSetRef& ref = parsed->coverSets[0];
    CHECK(ref.path == "cover/meadow.tsj");
    CHECK(ref.first == 2); // after the brush tileset's two tiles
    CHECK(ref.end == 4);

    const BuiltMap built = buildTileMap(*parsed);
    REQUIRE(built.map.cover().size() == 2u);
    CHECK(built.map.cover()[0] == CoverCell{.cell = {0, 0}, .floor = 0, .set = 0, .density = 1.5f});
    CHECK(built.map.cover()[1] == CoverCell{.cell = {1, 1}, .floor = 0, .set = 0, .density = 3.0f});

    const TerrainStyle style = scene::terrainStyleOf(*parsed);
    CHECK(style.coverSeed == 5u);
    REQUIRE(style.coverSets.size() == 1u);
    REQUIRE(style.coverSets[0].items.size() == 2u);
    const auto& items = style.coverSets[0].items;
    CHECK(items[0].tile == 2);
    CHECK(items[0].weight == 4.0f);
    CHECK(items[0].bend == 2.0f);
    CHECK(items[0].sway == 0.5f);
    CHECK(items[1].tile == 3);
    CHECK(items[1].sway == 0.0f);
    const std::vector<TileId> drawn = scene::drawnTiles(*parsed, style);
    CHECK(std::find(drawn.begin(), drawn.end(), TileId(2)) != drawn.end());
    CHECK(std::find(drawn.begin(), drawn.end(), TileId(3)) != drawn.end());
}
