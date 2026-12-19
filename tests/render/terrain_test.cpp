// Terrain chunks (roadmap M2.3, ARCHITECTURE.md §10.2, §10.4), 2:1 isometric: a two-level map built
// in code is drawn from static per-chunk instance buffers, with heroes standing on and around it,
// and matches a golden and a CPU depth-buffer reference; chunks outside the view are culled; an
// edit rebuilds the chunks that read the changed cell.

#include "depth_reference.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"
#include "terrain_tiles.hpp"

#include "app/game_project.hpp"
#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "render/terrain_quads.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_geometry.hpp"
#include "sim/world/tile_map.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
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

using namespace obskur::test::tiles;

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

// The two-level map: ground (level 0) with a dirt path, a mossy plateau (level 1) with a stone
// block (level 2) on it, a three-level pillar, and a hole.
TileMap twoLevelMap() {
    TileMap map({.size = {10, 10}});
    map.fillTerrain({0, 7}, {10, 1}, 1); // dirt path along row 7
    map.fillLevel({2, 2}, {4, 4}, 1); // plateau: cells x, y 2..5
    map.fillTerrain({2, 2}, {4, 4}, 3);
    map.fillLevel({3, 3}, {2, 1}, 2); // block on the plateau: cells (3, 3), (4, 3)
    map.fillTerrain({3, 3}, {2, 1}, 2);
    map.setLevel({7, 2}, 3); // pillar
    map.setTerrain({7, 2}, 2);
    map.setLevel({7, 7}, obskur::world::kHole);
    return map;
}

} // namespace

TEST_CASE("golden: a two-level map built in code, drawn from static chunk buffers") {
    auto engine = makeRenderEngine(kSky);
    // The map's diamond spans columns −160..159 and rows 0..159 (minus heights).
    obskur::test::setCameraTopLeft(*engine, {-160.0f, -10.0f});
    obskur::gfx::resetDebugCounters();
    const Tiles tiles(*engine);
    engine->setTerrain(twoLevelMap(), Tiles::style(), tiles.regions);

    // Heroes, submitted after the terrain is set: one on the ground in front of the plateau's
    // south face, one on the plateau, one behind the pillar.
    const Image red = makeHero({220, 60, 60, 255});
    const Image blue = makeHero({60, 120, 220, 255});
    const Image yellow = makeHero({230, 200, 60, 255});
    std::vector<Quad> sprites;
    const auto hero = [&](glm::vec3 foot, const Image& image) {
        const auto r = engine->atlas().add(image);
        REQUIRE(r.has_value());
        const DebugSprite s = obskur::billboardSprite(foot, {8, 23}, *r);
        engine->debugSprites().push_back(s);
        sprites.push_back({s, &image});
    };
    hero({64.0f, 100.0f, 0.0f}, red); // just south of the face at y = 96; foot pixel (−36, 82)
    hero({40.0f, 72.0f, 16.0f}, blue); // on the plateau; foot pixel (−32, 40)
    hero({112.0f, 16.0f, 0.0f}, yellow); // north-east of the pillar; foot pixel (96, 64)
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);

    // One chunk and one sprite batch.
    CHECK(engine->renderStats().terrainChunks == 1);
    CHECK(engine->renderStats().drawCalls == 2);
    const auto& stats = engine->terrain().stats();
    CHECK(stats.chunks == 1);
    // 10×10 cells minus the hole, plus south faces (plateau 4, block 2, pillar 3) and east faces
    // (plateau 4, block 1, pillar 3).
    CHECK(stats.quads == 10 * 10 - 1 + 9 + 8);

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
    // The red hero (columns −44..−29, rows 58..81) in front of the plateau's south face, which
    // covers (−36, 70).
    CHECK(at({-36, 70}) == red.at(8, 12));
    // The blue hero on the plateau (rows 16..39): its feet stand on the plateau's top.
    CHECK(at({-35, 39}) == blue.at(5, 23));
    // The yellow hero (columns 88..103, rows 40..63): the pillar's east face (columns 80..95)
    // hides its left part; its right part shows.
    CHECK(at({92, 50}) != yellow.at(4, 10));
    CHECK(at({100, 50}) == yellow.at(12, 10));
    // The hole (cell (7, 7), centre pixel (0, 120)) shows the clear colour.
    CHECK(at({0, 120}) == kSky8);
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

    // The view (320×180) is centred on the chunk corner at cell (32, 32), pixel (0, 512), where
    // chunks (0, 0), (1, 0), (0, 1) and (1, 1) meet.
    const glm::vec2 corner{-160.0f, 512.0f - 90.0f};
    obskur::test::setCameraTopLeft(*engine, corner);
    REQUIRE(engine->step(1));
    CHECK(engine->renderStats().terrainChunks == 4);
    CHECK(engine->renderStats().drawCalls == 4); // one per chunk, no sprites
    requireReference(*engine, terrainQuads(*engine, tiles));

    // Scroll so that only chunk (0, 0) is in view: rows 40..219 end above every other chunk's
    // first row (256 minus heights).
    obskur::test::setCameraTopLeft(*engine, {-160.0f, 40.0f});
    REQUIRE(engine->step(1));
    CHECK(engine->renderStats().terrainChunks == 1);
    requireReference(*engine, terrainQuads(*engine, tiles));

    // Raise the corner cell; its chunk and its neighbours' chunks rebuild.
    obskur::test::setCameraTopLeft(*engine, corner);
    const auto before = engine->terrain().stats().rebuilds;
    obskur::world::TileMap* m = engine->terrainMap();
    REQUIRE(m != nullptr);
    m->setLevel({32, 32}, 2);
    m->setTerrain({32, 32}, 2);
    engine->terrainCellChanged({32, 32});
    // Its chunk (1, 1), which also holds its south and east neighbours, and the chunks of its
    // north neighbour (1, 0) and of its west neighbour (0, 1).
    CHECK(engine->terrain().stats().rebuilds - before == 3);
    REQUIRE(engine->step(1));
    requireReference(*engine, terrainQuads(*engine, tiles));
    const glm::ivec2 origin = engine->cameraView().origin;
    // The raised cell's top at z = 32: a diamond at (−16, 480), stone; its centre is (0, 488).
    CHECK(engine->lastTarget().at(0 - origin.x, 488 - origin.y) == tiles.images[3].at(16, 8));
}

TEST_CASE("the terrain's map is the scene's collision map, edits included") {
    auto engine = makeRenderEngine(kSky);
    const Tiles tiles(*engine);
    TileMap map({.size = {40, 40}});
    map.fillLevel({10, 10}, {10, 10}, 1);
    engine->setTerrain(map, Tiles::style(), tiles.regions);
    const obskur::scene::Scene& scene = engine->scene();
    CHECK(scene.map().size() == map.size());
    CHECK(scene.map().level({12, 12}) == 1);
    const std::size_t walls = scene.physics().wallShapeCount();
    CHECK(walls > 0);

    // Raising a lone cell in the open adds its four cliff faces to the scene's walls.
    engine->terrainMap()->setLevel({30, 30}, 2);
    engine->terrainCellChanged({30, 30});
    CHECK(scene.map().level({30, 30}) == 2);
    CHECK(scene.physics().wallShapeCount() > walls);
}

TEST_CASE("terrain transitions: repaint four adjoining chunks in the seeded meadow") {
    auto engine = makeRenderEngine(kSky);
    auto& vfs = engine->assets().vfs();
    const auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    REQUIRE(vfs.mount(src / "assets"));
    REQUIRE(vfs.mount(src / "tests/fixtures/meadow"));
    const auto json = vfs.readText("game.json");
    REQUIRE(json);
    const auto manifest = obskur::parseManifest(*json);
    REQUIRE(manifest);
    std::string why;
    REQUIRE_MESSAGE(obskur::startProject(*engine, *manifest, &why), why);
    engine->assets().waitAll();
    obskur::test::setCameraTopLeft(*engine, {-160, 422});
    auto* map = engine->terrainMap();
    REQUIRE(map);
    const auto loaded = engine->assets().loadNow<obskur::world::TiledMap>("meadow.tmj");
    REQUIRE(loaded.ready());
    auto style = obskur::scene::terrainStyleOf(*loaded);
    const auto& terrain = engine->terrain();
    REQUIRE(terrain.geometry({0, 0}));
    CHECK(terrain.geometry({0, 0})->quads != buildChunkGeometry(*map, {0, 0}, style).quads);
    style.terrainSeed = manifest->terrainSeed;
    const auto verify = [&] {
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 2; ++x) {
                const glm::ivec2 chunk{x, y};
                REQUIRE(terrain.geometry(chunk));
                CHECK(terrain.geometry(chunk)->quads ==
                      buildChunkGeometry(*map, chunk, style).quads);
            }
    };
    verify();
    const auto before = terrain.stats().rebuilds;
    const auto original = terrain.geometry({0, 0})->quads;
    const auto manual = map->topTile({33, 32});
    REQUIRE(manual != obskur::world::kNoTile);
    map->setTerrain({32, 32}, 1);
    engine->terrainCellChanged({32, 32});
    CHECK(terrain.stats().rebuilds - before == 4);
    verify();
    const auto& diagonal = terrain.geometry({0, 0})->quads;
    REQUIRE(diagonal.size() == original.size());
    for (std::size_t i = 0; i < original.size(); ++i) {
        CHECK((diagonal[i] != original[i]) == (original[i].cell == glm::ivec2(31, 31)));
    }
    bool found = false;
    for (const auto& q : terrain.geometry({1, 1})->quads) {
        if (q.cell == glm::ivec2(33, 32)) {
            CHECK(q.tile == manual);
            found = true;
        }
    }
    CHECK(found);
    REQUIRE(engine->step(1));
    const auto golden = obskur::test::checkGolden("meadow_repaint", engine->lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    map->setTerrain({32, 32}, 0);
    engine->terrainCellChanged({32, 32});
    verify();
    CHECK(terrain.geometry({0, 0})->quads == original);
}

TEST_CASE("interiors: one pixel selects the matching actor and destination on either floor") {
    using namespace obskur;
    auto engine = makeRenderEngine(kSky);
    const Tiles tiles(*engine);
    TileMap map({.size = {20, 20}, .floors = 2});
    map.fillLevel({0, 0}, map.size(), world::kHole, 1);
    map.fillLevel({8, 9}, {5, 1}, 3, 1);
    engine->setTerrain(map, Tiles::style(), tiles.regions);
    test::setCameraTopLeft(*engine, {-160, 0});
    const auto grid = rpg::NavGrid::build(map, {}, {});
    const auto id =
        engine->addSpriteImage("test/deck", assets::Image(10, 12, {255, 55, 44, 255}), nullptr);
    const auto actor = [&](glm::vec3 pos) {
        auto e = engine->scene().spawn(pos);
        engine->scene().registry().emplace<scene::Sprite>(
            e, scene::Sprite{.image = id, .pivot = {5, 12}});
        return e;
    };
    const auto below = actor({104, 104, 0});
    const auto above = actor({152, 152, 48});
    REQUIRE(engine->step(2));
    CHECK(engine->pickEntity({160, 98}) == above);
    CHECK(engine->pickEntity({160, 98}, 0) == below);
    CHECK(engine->pickEntity({160, 98}, 1) == above);
    CHECK_FALSE(engine->pickEntity({160, 98}, 2));
    const rpg::NavCell a{{6, 6}, 0}, b{{9, 9}, 1};
    CHECK(engine->pickDestination({160, 104}, 0, grid) == a);
    CHECK(engine->pickDestination({160, 104}, 1, grid) == b);
    CHECK_FALSE(engine->pickDestination({160, 104}, -1, grid));
    CHECK_FALSE(engine->pickDestination({160, 40}, 1, grid));
    const auto blocked = rpg::NavGrid::build(map, {}, {.height = 60});
    CHECK_FALSE(engine->pickDestination({160, 152}, 0, blocked));
}
