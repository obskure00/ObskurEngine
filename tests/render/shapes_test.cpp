// Ramps, stairs, block props and depth-offset props (roadmap M2.4, ARCHITECTURE.md §4.6, §10.2),
// 2:1 isometric. Each scene is a golden that also matches the CPU depth-buffer reference exactly.
// Tile and prop art is generated from the geometry itself: a texel is opaque where the world
// point its centre shows lies on its surface, so any shift, wrong plane or wrong winner shows.

#include "depth_reference.hpp"
#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "core/projection.hpp"
#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "render/block_prop.hpp"
#include "render/terrain_quads.hpp"
#include "sim/world/terrain_geometry.hpp"
#include "sim/world/tile_map.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <ostream> // doctest prints the captured std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace {

using obskur::DebugSprite;
using obskur::Engine;
using obskur::NearnessPlane;
using obskur::assets::Image;
using obskur::render::AtlasRegion;
using obskur::test::makeRenderEngine;
using obskur::test::Quad;
using obskur::world::CellShape;
using obskur::world::TerrainQuad;
using obskur::world::TerrainStyle;
using obskur::world::TerrainSurface;
using obskur::world::TileId;
using obskur::world::TileMap;

constexpr glm::vec4 kSky{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kSky8{28, 23, 41, 255};
constexpr int T = 16;

glm::u8vec4 shade(glm::u8vec4 c, int amount) {
    for (int i = 0; i < 3; ++i) c[i] = std::uint8_t(std::clamp(int(c[i]) + amount, 0, 255));
    return c;
}

// A 4-unit world-space checker, so texels that land on the wrong world point show.
int checker(glm::vec3 w) {
    return (int(std::floor(w.x / 4)) + int(std::floor(w.y / 4)) + int(std::floor(w.z / 4))) & 1;
}

// A surface drawn in projection: the image covers the rectangle at pos of the given size; a
// texel is opaque where the world point its centre shows on `plane` passes `inside`.
Image makeSurface(glm::ivec2 pos, glm::ivec2 size, const NearnessPlane& plane,
                  const std::function<bool(glm::vec3)>& inside, glm::u8vec4 base) {
    Image image(size.x, size.y);
    for (int y = 0; y < size.y; ++y) {
        for (int x = 0; x < size.x; ++x) {
            const glm::vec2 s = glm::vec2(pos + glm::ivec2(x, y)) + 0.5f;
            const glm::vec3 w = obskur::worldFromNearness(s, plane.at(s));
            if (!inside(w)) continue;
            image.set(x, y, shade(base, checker(w) ? -16 : 0));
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
            if (head || gap) continue;
            const bool edge = x == 0 || x == 15 || y == 0 || y == 23;
            image.set(x, y, shade(base, edge ? -50 : ((x + y) % 3) * 10));
        }
    }
    return image;
}

bool within(float v, float lo, float hi) {
    return v >= lo && v < hi;
}

// Terrain tiles drawn from the geometry: each tile id gets the art of the first quad that uses
// it. Tops and slopes cover their cell; faces cover their cell's edge between their row's level
// and the surface above it (so a ramp's side is a triangle).
struct TerrainArt {
    std::vector<Image> images;
    std::vector<AtlasRegion> regions;

    TerrainArt(Engine& engine, const TileMap& map, const TerrainStyle& style, int tileCount,
               const std::function<glm::u8vec4(TileId)>& colour) {
        images.resize(std::size_t(tileCount));
        std::vector<bool> made(std::size_t(tileCount), false);
        const glm::ivec2 chunks = map.chunkCount();
        const float L = float(map.levelHeight());
        for (int cy = 0; cy < chunks.y; ++cy) {
            for (int cx = 0; cx < chunks.x; ++cx) {
                const auto g = obskur::world::buildChunkGeometry(map, {cx, cy}, style);
                for (const TerrainQuad& q : g.quads) {
                    if (made[q.tile]) continue;
                    made[q.tile] = true;
                    const glm::vec2 lo = glm::vec2(q.cell) * float(T);
                    const glm::vec2 hi = lo + float(T);
                    const float zLo = float(q.level) * L, zHi = zLo + L;
                    std::function<bool(glm::vec3)> inside;
                    switch (q.surface) {
                    case TerrainSurface::Top:
                    case TerrainSurface::Slope:
                    case TerrainSurface::Billboard: // no decor in this map
                        inside = [=](glm::vec3 w) {
                            return within(w.x, lo.x, hi.x) && within(w.y, lo.y, hi.y);
                        };
                        break;
                    case TerrainSurface::SouthFace:
                        inside = [=, &map](glm::vec3 w) {
                            if (!within(w.x, lo.x, hi.x)) return false;
                            const float top = *obskur::world::surfaceZ(map, q.cell, {w.x, hi.y});
                            return within(w.z, zLo, std::min(zHi, top));
                        };
                        break;
                    case TerrainSurface::EastFace:
                        inside = [=, &map](glm::vec3 w) {
                            if (!within(w.y, lo.y, hi.y)) return false;
                            const float top = *obskur::world::surfaceZ(map, q.cell, {hi.x, w.y});
                            return within(w.z, zLo, std::min(zHi, top));
                        };
                        break;
                    }
                    images[q.tile] = makeSurface(q.pos, q.size, q.plane, inside, colour(q.tile));
                }
            }
        }
        for (Image& image : images) {
            if (image.empty()) image = Image(1, 1, {255, 0, 255, 255});
            const auto r = engine.atlas().add(image);
            REQUIRE(r.has_value());
            regions.push_back(*r);
        }
    }
};

std::vector<Quad> terrainQuads(const Engine& engine, const TerrainArt& art) {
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
                               &art.images[q.tile]});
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

void checkGolden(const char* name, const Engine& engine) {
    const auto golden = obskur::test::checkGolden(name, engine.lastTarget(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}

// Tile ids for the shapes map.
enum : TileId {
    kGrass,
    kStone,
    kCliffL,
    kCliffM,
    kCliffR,
    kCliffS,
    kEastL,
    kEastM,
    kEastR,
    kEastS,
    kRampN,
    kRampE,
    kRampS,
    kRampW,
    kStairsN,
    kStairsS,
    kSouthSideE,
    kSouthSideW,
    kEastSideN,
    kEastSideS,
    kTileCount
};

TerrainStyle shapesStyle() {
    TerrainStyle s;
    s.tops = {{kGrass}, {kStone}};
    for (int i = 0; i < 4; ++i) {
        s.southCliff[i] = TileId(kCliffL + i);
        s.eastCliff[i] = TileId(kEastL + i);
        s.ramp[i] = TileId(kRampN + i);
    }
    s.stairs[0] = kStairsN;
    s.stairs[1] = kStairsS;
    s.rampSouthSide[0] = kSouthSideE;
    s.rampSouthSide[1] = kSouthSideW;
    s.rampEastSide[0] = kEastSideN;
    s.rampEastSide[1] = kEastSideS;
    return s;
}

glm::u8vec4 shapesColour(TileId tile) {
    switch (tile) {
    case kGrass:
        return {70, 130, 60, 255};
    case kStone:
        return {150, 150, 160, 255};
    case kRampN:
    case kRampE:
    case kRampS:
    case kRampW:
        return {190, 160, 110, 255};
    case kStairsN:
    case kStairsS:
        return {200, 120, 90, 255};
    case kSouthSideE:
    case kSouthSideW:
    case kEastSideN:
    case kEastSideS:
        return {130, 100, 150, 255};
    default:
        // Cliffs: south faces lighter than east faces, edge tiles a little darker.
        return tile < kEastL ? shade({120, 90, 70, 255}, -8 * (tile - kCliffL))
                             : shade({90, 66, 52, 255}, -8 * (tile - kEastL));
    }
}

DebugSprite addHero(Engine& engine, std::vector<Quad>& sprites, const Image& image,
                    glm::vec3 foot) {
    const auto r = engine.atlas().add(image);
    REQUIRE(r.has_value());
    const DebugSprite s = obskur::billboardSprite(foot, {8, 23}, *r);
    engine.debugSprites().push_back(s);
    sprites.push_back({s, &image});
    return s;
}

} // namespace

TEST_CASE("golden: ramps and stairs are general planes that characters stand on") {
    auto engine = makeRenderEngine(kSky);
    obskur::gfx::resetDebugCounters();
    // A plateau (level 1) over rows 0–2 with a ramp (2, 3) and stairs (5, 3) climbing north onto
    // it; a stone block (level 1) at (0..1, 5..6) with a ramp (2, 5) rising west onto it; a
    // south ramp (6, 6) seen edge-on, leading onto a ledge at (6, 7).
    TileMap map({.size = {8, 9}});
    map.fillLevel({0, 0}, {8, 3}, 1);
    map.setShape({2, 3}, CellShape::RampN);
    map.setShape({5, 3}, CellShape::StairsN);
    map.fillLevel({0, 5}, {2, 2}, 1);
    map.fillTerrain({0, 5}, {2, 2}, 1);
    map.setShape({2, 5}, CellShape::RampW);
    map.setShape({6, 6}, CellShape::RampS);
    map.setLevel({6, 7}, 1);
    const TerrainStyle style = shapesStyle();
    const TerrainArt art(*engine, map, style, kTileCount, shapesColour);
    engine->setTerrain(map, style, art.regions);
    obskur::test::setCameraTopLeft(*engine, {-150.0f, -30.0f});

    // Heroes standing halfway up the north ramp, on the stairs, on the west ramp, and on the
    // ground beside the north ramp's foot.
    const Image red = makeHero({220, 60, 60, 255});
    const Image blue = makeHero({60, 120, 220, 255});
    const Image yellow = makeHero({230, 200, 60, 255});
    const Image purple = makeHero({200, 90, 200, 255});
    std::vector<Quad> sprites;
    const auto ground = [&](glm::vec2 xy) {
        const glm::ivec2 cell{int(xy.x) / T, int(xy.y) / T};
        return glm::vec3(xy, *obskur::world::surfaceZ(map, cell, xy));
    };
    addHero(*engine, sprites, red, ground({40.0f, 56.0f}));
    addHero(*engine, sprites, blue, ground({88.0f, 54.0f}));
    addHero(*engine, sprites, yellow, ground({38.0f, 88.0f}));
    addHero(*engine, sprites, purple, ground({24.0f, 72.0f}));
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);

    const auto* g = engine->terrain().geometry({0, 0});
    REQUIRE(g != nullptr);
    int slopes = 0;
    for (const TerrainQuad& q : g->quads) slopes += q.surface == TerrainSurface::Slope ? 1 : 0;
    CHECK(slopes == 3); // the north ramp, the stairs and the west ramp; the south ramp is edge-on

    checkGolden("shapes_ramps", *engine);
    std::vector<Quad> quads = terrainQuads(*engine, art);
    quads.insert(quads.end(), sprites.begin(), sprites.end());
    requireReference(*engine, quads);

    // The red hero's feet (foot pixel (−16, 56 − 8)) are not cut by the ramp they stand on.
    const glm::ivec2 origin = engine->cameraView().origin;
    const glm::ivec2 foot = obskur::snapToPixel(ground({40.0f, 56.0f}));
    CHECK(engine->lastTarget().at(foot.x - 3 - origin.x, foot.y - 1 - origin.y) == red.at(5, 23));
}

TEST_CASE("golden: a block prop's top and faces sort against characters on every side") {
    auto engine = makeRenderEngine(kSky);
    obskur::gfx::resetDebugCounters();
    TileMap map({.size = {8, 8}});
    const TerrainStyle style = shapesStyle();
    const TerrainArt art(*engine, map, style, kTileCount, shapesColour);
    engine->setTerrain(map, style, art.regions);
    obskur::test::setCameraTopLeft(*engine, {-150.0f, -30.0f});

    // A crate 32 × 16 × 16 with its north-west bottom corner at (32, 40, 0).
    const glm::ivec3 box{32, 16, 16};
    const glm::ivec2 size = obskur::render::blockPropImageSize(box);
    Image crate(size.x, size.y);
    const glm::u8vec4 colours[3] = {{200, 170, 110, 255}, {160, 120, 70, 255}, {120, 90, 55, 255}};
    for (int y = 0; y < size.y; ++y) {
        for (int x = 0; x < size.x; ++x) {
            const auto s = obskur::render::blockPropSurfaceAt(box, {x, y});
            if (s == obskur::render::BlockSurface::None) continue;
            const bool plank = (x + 2 * y) % 8 < 2;
            crate.set(x, y, shade(colours[static_cast<int>(s)], plank ? -30 : 0));
        }
    }
    const auto parts = obskur::render::splitBlockProp(crate, box);
    AtlasRegion regions[3];
    for (int i = 0; i < 3; ++i) {
        const auto r = engine->atlas().add(parts[std::size_t(i)]);
        REQUIRE(r.has_value());
        regions[i] = *r;
    }
    std::vector<Quad> sprites;
    const glm::vec3 corner{32.0f, 40.0f, 0.0f};
    const auto prop = obskur::blockProp(corner, box, regions[0], regions[1], regions[2]);
    for (int i = 0; i < 3; ++i) {
        engine->debugSprites().push_back(prop[std::size_t(i)]);
        sprites.push_back({prop[std::size_t(i)], &parts[std::size_t(i)]});
    }
    // The top vertex of the image's box at (32, 40, 16) is pixel (−8, 20): pos (−24, 20).
    CHECK(prop[0].pos == glm::ivec2(-24, 20));
    CHECK(prop[1].plane == obskur::southFacePlane(56.0f));
    CHECK(prop[2].plane == obskur::eastFacePlane(64.0f));

    const Image red = makeHero({220, 60, 60, 255});
    const Image blue = makeHero({60, 120, 220, 255});
    const Image yellow = makeHero({230, 200, 60, 255});
    const Image purple = makeHero({200, 90, 200, 255});
    addHero(*engine, sprites, red, {40.0f, 60.0f, 0.0f}); // in front of the south face
    addHero(*engine, sprites, blue, {48.0f, 48.0f, 16.0f}); // on top
    addHero(*engine, sprites, yellow, {44.0f, 34.0f, 0.0f}); // behind, to the north
    addHero(*engine, sprites, purple, {68.0f, 44.0f, 0.0f}); // in front of the east face
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);

    checkGolden("shapes_block_prop", *engine);
    std::vector<Quad> quads = terrainQuads(*engine, art);
    quads.insert(quads.end(), sprites.begin(), sprites.end());
    requireReference(*engine, quads);
}

TEST_CASE("golden: a depth-offset map lets a boulder's bulge cover a character beside it") {
    auto engine = makeRenderEngine(kSky);
    obskur::gfx::resetDebugCounters();
    TileMap map({.size = {8, 8}});
    const TerrainStyle style = shapesStyle();
    const TerrainArt art(*engine, map, style, kTileCount, shapesColour);
    engine->setTerrain(map, style, art.regions);
    obskur::test::setCameraTopLeft(*engine, {-150.0f, -30.0f});

    // A round boulder, 32 × 24, standing as a billboard; its material bulges toward the camera
    // by up to Δ = 6 at its centre.
    Image boulder(32, 24);
    Image material(32, 24, obskur::render::kNeutralMaterial);
    for (int y = 0; y < 24; ++y) {
        for (int x = 0; x < 32; ++x) {
            const float dx = (float(x) + 0.5f - 16.0f) / 16.0f;
            const float dy = (float(y) + 0.5f - 24.0f) / 24.0f;
            const float r2 = dx * dx + dy * dy;
            if (r2 >= 1.0f) continue;
            const int bulge = int(std::lround(6.0 * std::sqrt(1.0 - double(r2))));
            boulder.set(x, y, shade({140, 135, 130, 255}, (x / 4 + y / 4) % 2 ? -14 : 0));
            material.set(x, y, {128, 128, 255, std::uint8_t(128 + bulge)});
        }
    }
    const auto rb = engine->atlas().add(boulder);
    REQUIRE(rb.has_value());
    REQUIRE(engine->atlas().setMaterial(*rb, material));
    std::vector<Quad> sprites;
    // The same boulder twice: with the depth-offset map (left) and without it (right).
    DebugSprite withOffset = obskur::billboardSprite({48.0f, 80.0f, 0.0f}, {16, 23}, *rb);
    withOffset.depthOffset = true;
    const DebugSprite plain = obskur::billboardSprite({96.0f, 32.0f, 0.0f}, {16, 23}, *rb);
    engine->debugSprites().push_back(withOffset);
    engine->debugSprites().push_back(plain);
    sprites.push_back({withOffset, &boulder, &material});
    sprites.push_back({plain, &boulder, &material});
    // A hero just south-east of each boulder's foot: x + y is 4 more, so its billboard is 6
    // nearness units nearer than the flat card, but less near than the bulge (up to 2Δ = 12).
    const Image red = makeHero({220, 60, 60, 255});
    const Image blue = makeHero({60, 120, 220, 255});
    const DebugSprite a = addHero(*engine, sprites, red, {58.0f, 74.0f, 0.0f});
    const DebugSprite b = addHero(*engine, sprites, blue, {106.0f, 26.0f, 0.0f});
    REQUIRE(engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    CHECK(engine->renderStats().drawCalls >= 2);

    checkGolden("shapes_depth_offset", *engine);
    std::vector<Quad> quads = terrainQuads(*engine, art);
    quads.insert(quads.end(), sprites.begin(), sprites.end());
    requireReference(*engine, quads);

    // At the hero's left edge, over each boulder's centre column region: the offset boulder
    // covers its hero, the plain one does not.
    const glm::ivec2 origin = engine->cameraView().origin;
    const auto at = [&](glm::ivec2 p) {
        return engine->lastTarget().at(p.x - origin.x, p.y - origin.y);
    };
    const glm::ivec2 pa = a.pos + glm::ivec2(2, 14);
    const glm::ivec2 pb = b.pos + glm::ivec2(2, 14);
    CHECK(at(pa) != red.at(2, 14));
    CHECK(at(pb) == blue.at(2, 14));
}
