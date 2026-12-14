// Terrain chunks (roadmap M2.3, ARCHITECTURE.md §10.2, §10.4): a two-level map built in code is
// drawn from static per-chunk instance buffers, with heroes standing on and around it, and
// matches a golden and a CPU depth-buffer reference; chunks outside the view are culled; an edit
// rebuilds the chunks that read the changed cell.

#include "depth_reference.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "render/terrain_quads.hpp"
#include "sim/world/terrain_geometry.hpp"
#include "sim/world/tile_map.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <ostream> // doctest prints the captured std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace {

using obskur::DebugSprite;
using obskur::Engine;
using obskur::assets::Image;
using obskur::render::AtlasRegion;
using obskur::test::makeRenderEngine;
using obskur::test::Quad;
using obskur::world::TerrainStyle;
using obskur::world::TileMap;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kSky8{28, 23, 41, 255};

// A 16×16 tile: a base colour with a pattern that differs per tile, so a wrong tile, a shift or
// a wrong winner shows. mark draws a darker strip on the left (1), right (2) or both (3) edges,
// the way cliff edge tiles differ.
Image makeTile(glm::u8vec4 base, int seed, int mark = 0) {
    Image image(16, 16);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            glm::u8vec4 c = base;
            int shade =
                ((x * 3 + y * 5 + seed * 7) % 11 == 0) ? 30 : (((x + y) / 4 + seed) % 2) * -12;
            if (((mark & 1) && x < 2) || ((mark & 2) && x > 13)) shade = -60;
            for (int i = 0; i < 3; ++i) c[i] = std::uint8_t(std::clamp(int(c[i]) + shade, 0, 255));
            image.set(x, y, c);
        }
    }
    return image;
}

Image makeHero(glm::u8vec4 base) {
    Image image(16, 24);
    for (int y = 0; y < 24; ++y) {
        for (int x = 0; x < 16; ++x) {
            const bool head = y < 8 && (x < 4 || x > 11);
            const bool gap = y > 19 && x > 6 && x < 9;
            const int shade = (x == 0 || x == 15 || y == 0 || y == 23) ? -50 : ((x + y) % 3) * 10;
            glm::u8vec4 c = base;
            for (int i = 0; i < 3; ++i) c[i] = std::uint8_t(std::clamp(int(c[i]) + shade, 0, 255));
            image.set(x, y, head || gap ? glm::u8vec4(0, 0, 0, 0) : c);
        }
    }
    return image;
}

// Tile ids: 0, 1 grass variants; 2 dirt; 3 stone (the high block); 4–7 cliff left, middle,
// right, single; 8 the plateau's moss.
struct Tiles {
    std::vector<Image> images{
        makeTile({70, 130, 60, 255}, 0),    makeTile({80, 140, 64, 255}, 1),
        makeTile({140, 110, 80, 255}, 2),   makeTile({150, 150, 160, 255}, 3),
        makeTile({110, 85, 70, 255}, 4, 1), makeTile({110, 85, 70, 255}, 5, 0),
        makeTile({110, 85, 70, 255}, 6, 2), makeTile({110, 85, 70, 255}, 7, 3),
        makeTile({120, 160, 90, 255}, 8)};
    std::vector<AtlasRegion> regions;

    explicit Tiles(Engine& engine) {
        for (const Image& image : images) {
            const auto r = engine.atlas().add(image);
            REQUIRE(r.has_value());
            regions.push_back(*r);
        }
    }

    static TerrainStyle style() {
        TerrainStyle s;
        s.tops = {{0, 1}, {2}, {3}, {8}};
        s.cliff[0] = 4;
        s.cliff[1] = 5;
        s.cliff[2] = 6;
        s.cliff[3] = 7;
        return s;
    }
};

// The terrain quads the engine built, in draw order, as reference quads.
std::vector<Quad> terrainQuads(const Engine& engine, const Tiles& tiles) {
    std::vector<Quad> out;
    const TileMap* map = const_cast<Engine&>(engine).terrainMap();
    REQUIRE(map != nullptr);
    const glm::ivec2 chunks = map->chunkCount();
    for (int cy = 0; cy < chunks.y; ++cy) {
        for (int cx = 0; cx < chunks.x; ++cx) {
            const auto* g = engine.terrain().geometry({cx, cy});
            REQUIRE(g != nullptr);
            for (const auto& q : g->quads) {
                out.push_back({{.pos = q.pos,
                                .plane = q.plane,
                                .kind = obskur::render::surfaceKindOf(q.surface)},
                               &tiles.images[q.tile]});
            }
        }
    }
    return out;
}

void requireReference(const Engine& engine, const std::vector<Quad>& quads) {
    const Image& frame = engine.lastTarget();
    const Image expected = obskur::test::referenceFrame(
        quads, {frame.width, frame.height}, engine.cameraView().origin, engine.depthRange(), kSky8);
    const auto diff = obskur::test::compareImages(frame, expected, 0);
    CHECK_MESSAGE(diff.matches(), obskur::test::describe(diff, frame, expected, 0));
}

// The two-level map: ground (level 0) with a dirt path, a plateau (level 1) with a stone block
// (level 2) on it, a three-level pillar, and a hole.
TileMap twoLevelMap() {
    TileMap map({.size = {22, 14}});
    map.fillTerrain({0, 8}, {22, 2}, 1);  // dirt path
    map.fillLevel({2, 1}, {8, 4}, 1);     // plateau: cells x 2..9, y 1..4
    map.fillTerrain({2, 1}, {8, 4}, 3);
    map.fillLevel({4, 1}, {3, 2}, 2);     // block on the plateau
    map.fillTerrain({4, 1}, {3, 2}, 2);
    map.setLevel({14, 6}, 3);             // pillar
    map.setTerrain({14, 6}, 2);
    map.setLevel({17, 7}, obskur::world::kHole);
    return map;
}

} // namespace

TEST_CASE("golden: a two-level map built in code, drawn from static chunk buffers") {
    auto engine = makeRenderEngine(kSky);
    engine->camera().position = {-8.0f, -40.0f};
    obskur::gfx::resetDebugCounters();
    const Tiles tiles(*engine);
    engine->setTerrain(twoLevelMap(), Tiles::style(), tiles.regions);

    // Heroes, submitted after the terrain is set: one on the ground in front of the plateau's
    // face, one on the plateau, one behind the pillar.
    const Image red = makeHero({220, 60, 60, 255});
    const Image blue = makeHero({60, 120, 220, 255});
    const Image yellow = makeHero({230, 200, 60, 255});
    std::vector<Quad> sprites;
    const auto hero = [&](glm::vec3 foot, const Image& image) {
        const auto r = engine->atlas().add(image);
        REQUIRE(r.has_value());
        const DebugSprite s = obskur::uprightSprite(foot, {8, 23}, *r);
        engine->debugSprites().push_back(s);
        sprites.push_back({s, &image});
    };
    hero({104.0f, 88.0f, 0.0f}, red);     // y = 88: just south of the face at y = 80
    hero({136.0f, 40.0f, 16.0f}, blue);   // on the plateau
    hero({240.0f, 94.0f, 0.0f}, yellow);  // north of the pillar's face (y = 112), half behind it
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);

    // One chunk and one sprite batch.
    CHECK(engine->renderStats().terrainChunks == 1);
    CHECK(engine->renderStats().drawCalls == 2);
    const auto& stats = engine->terrain().stats();
    CHECK(stats.chunks == 1);
    // 22×14 cells minus the hole, plus faces: plateau 8 + block 3 + pillar 3.
    CHECK(stats.quads == 22 * 14 - 1 + 8 + 3 + 3);

    const auto golden = obskur::test::checkGolden("terrain_two_level", engine->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    std::vector<Quad> quads = terrainQuads(*engine, tiles);
    quads.insert(quads.end(), sprites.begin(), sprites.end());
    requireReference(*engine, quads);

    // Spot checks against the scene, in projected world pixels.
    const glm::ivec2 origin = engine->cameraView().origin;
    const auto at = [&](glm::ivec2 w) {
        return engine->lastTarget().at(w.x - origin.x, w.y - origin.y);
    };
    // The red hero (rows 64..87, columns 96..111) in front of the plateau's face (rows 64..79).
    CHECK(at({104, 70}) == red.at(8, 6));
    // The blue hero on the plateau (base row 24): its feet above the plateau's top.
    CHECK(at({133, 23}) == blue.at(5, 23));
    // The yellow hero's left half (columns 232..239) is hidden by the pillar (columns 224..239,
    // face rows 64..111); its right half shows.
    CHECK(at({236, 80}) == tiles.images[7].at(12, 0));
    CHECK(at({244, 80}) == yellow.at(12, 80 - 70));
    // The hole shows the clear colour.
    CHECK(at({17 * 16 + 8, 7 * 16 + 8}) == kSky8);
}

TEST_CASE("chunks outside the view are culled; edits rebuild the chunks that read the cell") {
    auto engine = makeRenderEngine(kSky);
    const Tiles tiles(*engine);
    TileMap map({.size = {100, 80}});
    // Plateaus that cross chunk borders (32 cells).
    map.fillLevel({20, 20}, {30, 14}, 1);
    map.fillLevel({60, 28}, {10, 10}, 2);
    map.fillTerrain({0, 40}, {100, 3}, 1);
    engine->setTerrain(map, Tiles::style(), tiles.regions);
    CHECK(engine->terrain().stats().chunks == 12);

    // The view (320×180) straddles the chunk corner at cell (32, 32) = pixel (512, 512).
    engine->camera().position = {512.0f - 160.0f, 512.0f - 90.0f - 16.0f};
    REQUIRE(engine->step(1));
    CHECK(engine->renderStats().terrainChunks == 4);
    CHECK(engine->renderStats().drawCalls == 4); // one per chunk, no sprites
    requireReference(*engine, terrainQuads(*engine, tiles));

    // Scroll so that only one chunk is in view.
    engine->camera().position = {100.0f, 100.0f};
    REQUIRE(engine->step(1));
    CHECK(engine->renderStats().terrainChunks == 1);
    requireReference(*engine, terrainQuads(*engine, tiles));

    // Raise a cell next to the chunk border; its own chunk and its north neighbour's rebuild.
    engine->camera().position = {512.0f - 160.0f, 512.0f - 90.0f - 16.0f};
    const auto before = engine->terrain().stats().rebuilds;
    obskur::world::TileMap* m = engine->terrainMap();
    REQUIRE(m != nullptr);
    m->setLevel({32, 32}, 2);
    m->setTerrain({32, 32}, 2);
    engine->terrainCellChanged({32, 32});
    // Its chunk (1, 1), the chunk of its north neighbour (1, 0) and of its west neighbour (0, 1).
    CHECK(engine->terrain().stats().rebuilds - before == 3);
    REQUIRE(engine->step(1));
    requireReference(*engine, terrainQuads(*engine, tiles));
    const glm::ivec2 origin = engine->cameraView().origin;
    // The raised cell's top at z = 32: rows 512 − 32 .. 512 − 17, stone.
    CHECK(engine->lastTarget().at(512 + 4 - origin.x, 512 - 32 + 4 - origin.y) ==
          tiles.images[3].at(4, 4));
}
