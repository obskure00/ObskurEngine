// Terrain chunks (roadmap M2.3, ARCHITECTURE.md §10.2, §10.4), 2:1 isometric: a two-level map built
// in code is drawn from static per-chunk instance buffers, with heroes standing on and around it,
// and matches a golden and a CPU depth-buffer reference; chunks outside the view are culled; an
// edit rebuilds the chunks that read the changed cell.

#include "depth_reference.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "render/terrain_quads.hpp"
#include "sim/scene/scene.hpp"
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

glm::u8vec4 shaded(glm::u8vec4 c, int shade) {
    for (int i = 0; i < 3; ++i) c[i] = std::uint8_t(std::clamp(int(c[i]) + shade, 0, 255));
    return c;
}

// A pattern that differs per tile, so a wrong tile, a shift or a wrong winner shows.
int pattern(int x, int y, int seed) {
    return ((x * 3 + y * 5 + seed * 7) % 11 == 0) ? 30 : (((x + y) / 4 + seed) % 2) * -12;
}

// A 32×16 diamond top tile (T = 16). A pixel is inside when the world point its centre shows,
// (u, v) from the cell's north corner, lies in [0, 16)²; pixel centres never fall on an edge, so
// neighbouring diamonds partition the plane exactly.
Image makeTop(glm::u8vec4 base, int seed) {
    Image image(32, 16);
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 32; ++x) {
            const float dx = float(x) + 0.5f - 16.0f, dy = float(y) + 0.5f;
            const float u = dy + dx / 2, v = dy - dx / 2;
            if (u < 0 || u >= 16 || v < 0 || v >= 16) continue;
            image.set(x, y, shaded(base, pattern(x, y, seed)));
        }
    }
    return image;
}

// A 16×24 cliff tile (T × (T/2 + L)): a parallelogram running down-right (south face) or
// down-left (east face). mark darkens the left (1), right (2) or both (3) ends on screen, the
// way cliff edge tiles differ.
Image makeCliff(glm::u8vec4 base, int seed, int mark, bool eastFace) {
    Image image(16, 24);
    for (int y = 0; y < 24; ++y) {
        for (int x = 0; x < 16; ++x) {
            // How far below the row's top edge the pixel centre is, in z.
            const float along = eastFace ? 16.0f - (float(x) + 0.5f) : float(x) + 0.5f;
            const float dz = float(y) + 0.5f - along / 2;
            if (dz < 0 || dz >= 16) continue;
            int shade = pattern(x, y, seed);
            if (((mark & 1) && x < 2) || ((mark & 2) && x > 13)) shade = -60;
            image.set(x, y, shaded(base, eastFace ? shade - 20 : shade));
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

// Tile ids: 0, 1 grass variants; 2 dirt; 3 stone (the high block); 4–7 south cliff left,
// middle, right, single; 8 the plateau's moss; 9–12 east cliff left, middle, right, single.
struct Tiles {
    std::vector<Image> images{makeTop({70, 130, 60, 255}, 0),
                              makeTop({80, 140, 64, 255}, 1),
                              makeTop({140, 110, 80, 255}, 2),
                              makeTop({150, 150, 160, 255}, 3),
                              makeCliff({110, 85, 70, 255}, 4, 1, false),
                              makeCliff({110, 85, 70, 255}, 5, 0, false),
                              makeCliff({110, 85, 70, 255}, 6, 2, false),
                              makeCliff({110, 85, 70, 255}, 7, 3, false),
                              makeTop({120, 160, 90, 255}, 8),
                              makeCliff({110, 85, 70, 255}, 9, 1, true),
                              makeCliff({110, 85, 70, 255}, 10, 0, true),
                              makeCliff({110, 85, 70, 255}, 11, 2, true),
                              makeCliff({110, 85, 70, 255}, 12, 3, true)};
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
        for (int i = 0; i < 4; ++i) {
            s.southCliff[i] = obskur::world::TileId(4 + i);
            s.eastCliff[i] = obskur::world::TileId(9 + i);
        }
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
