// demo_m2 (roadmap M2.4): the M2 demo. A multi-level isometric map built in code from the devart
// terrain sheet (seed 1): plateaus with cliff faces, a raised block, pillars, ramps and stairs,
// a pond hole, crates as block props, and devart characters walking over it all at the height
// of the ground under their feet. The F1 overlay shows what is under the cursor: the surface,
// its nearness and the world position and height it reconstructs to.
//
//   demo_m2 [--camera-mode pixel|smooth] [--scale-mode ...] [--frames N] [--hidden]

#include <obskur/obskur.hpp>

#include "app/engine.hpp"
#include "core/log.hpp"
#include "core/projection.hpp"
#include "render/atlas.hpp"
#include "render/block_prop.hpp"
#include "sim/world/terrain_geometry.hpp"
#include "sim/world/tile_map.hpp"
#include "tools/devart/devart.hpp"

#include <glm/common.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace {

using obskur::DebugSprite;
using obskur::Engine;
using obskur::render::AtlasRegion;
using obskur::world::CellShape;
using obskur::world::TileId;
using obskur::world::TileMap;
namespace devart = obskur::devart;

constexpr int T = devart::kTileSize;
constexpr glm::ivec2 kMapCells{48, 48};
constexpr int kWalkers = 16;

// The terrain sheet's tiles, in TileId order.
constexpr const char* kTileNames[] = {
    "top_grass_0",
    "top_grass_1",
    "top_grass_2",
    "top_grass_3",
    "top_dirt_0",
    "top_dirt_1",
    "top_stone_0",
    "top_stone_1",
    "cliff_south_left",
    "cliff_south_middle",
    "cliff_south_right",
    "cliff_south_single",
    "cliff_east_left",
    "cliff_east_middle",
    "cliff_east_right",
    "cliff_east_single",
    "ramp_side_south_e",
    "ramp_side_south_w",
    "ramp_side_east_n",
    "ramp_side_east_s",
    "ramp_n",
    "ramp_w",
    "stairs_n",
};

enum Terrain : std::uint8_t { Grass = 0, Dirt = 1, Stone = 2 };

obskur::world::TerrainStyle style() {
    obskur::world::TerrainStyle s;
    s.tops = {{0, 1, 2, 3}, {4, 5}, {6, 7}};
    for (int i = 0; i < 4; ++i) {
        s.southCliff[i] = TileId(8 + i);
        s.eastCliff[i] = TileId(12 + i);
    }
    s.rampSouthSide[0] = 16;
    s.rampSouthSide[1] = 17;
    s.rampEastSide[0] = 18;
    s.rampEastSide[1] = 19;
    s.ramp[0] = 20; // rising north
    s.ramp[3] = 21; // rising west
    s.stairs[0] = 22;
    return s;
}

TileMap buildMap() {
    TileMap map({.size = kMapCells});
    // Dirt paths.
    map.fillTerrain({0, 22}, {kMapCells.x, 2}, Dirt);
    map.fillTerrain({12, 19}, {2, kMapCells.y - 19}, Dirt);
    // A plateau (level 1) with a ramp and stairs climbing north onto it from the path.
    map.fillLevel({8, 6}, {20, 12}, 1);
    map.setShape({12, 18}, CellShape::RampN);
    map.setShape({13, 18}, CellShape::RampN);
    map.setTerrain({12, 18}, Dirt);
    map.setTerrain({13, 18}, Dirt);
    map.setShape({20, 18}, CellShape::StairsN);
    // A stone block (level 2) on the plateau, with a ramp rising west onto it.
    map.fillLevel({14, 8}, {6, 4}, 2);
    map.fillTerrain({14, 8}, {6, 4}, Stone);
    map.setShape({20, 9}, CellShape::RampW);
    map.setLevel({20, 9}, 1);
    // Pillars.
    map.setLevel({32, 10}, 3);
    map.setTerrain({32, 10}, Stone);
    map.setLevel({36, 14}, 2);
    map.setTerrain({36, 14}, Stone);
    // A pond (a hole in the ground).
    map.fillLevel({28, 28}, {4, 3}, obskur::world::kHole);
    // A terraced hill to the south-east: level 1 with a level-2 top, stairs up from the north
    // path... and a ramp from the south.
    map.fillLevel({34, 30}, {11, 11}, 1);
    map.fillLevel({38, 33}, {5, 5}, 2);
    map.fillTerrain({38, 33}, {5, 5}, Stone);
    map.setShape({36, 41}, CellShape::RampN);
    map.setTerrain({36, 41}, Dirt);
    map.setShape({40, 38}, CellShape::StairsN);
    map.setLevel({40, 38}, 1);
    return map;
}

struct Walker {
    glm::vec2 xy{0.0f, 0.0f}; // foot, world pixels
    int dir = 0;    // 0 +y (south), 1 −x (west), 2 +x (east), 3 −y (north): devart rows
    int turnIn = 0; // steps until the next change of direction
    std::size_t sprite = 0;
};

const char* surfaceName(obskur::world::TerrainSurface s) {
    switch (s) {
    case obskur::world::TerrainSurface::Top:
        return "top";
    case obskur::world::TerrainSurface::SouthFace:
        return "south face";
    case obskur::world::TerrainSurface::EastFace:
        return "east face";
    case obskur::world::TerrainSurface::Slope:
        return "slope";
    }
    return "?";
}

struct Demo {
    std::vector<AtlasRegion> tiles;
    AtlasRegion character{};
    std::vector<Walker> walkers;
    std::uint64_t steps = 0;
    std::uint32_t rng = 0x6d2b79f5u;

    std::uint32_t next() { // xorshift32
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    }

    AtlasRegion characterFrame(int dir, int frame) const {
        AtlasRegion r = character;
        r.pos += glm::ivec2(frame * devart::kCharacterFrame.x, dir * devart::kCharacterFrame.y);
        r.size = r.capacity = devart::kCharacterFrame;
        return r;
    }

    // The ground height at a world point, or nothing over a hole or off the map.
    static std::optional<float> groundAt(const TileMap& map, glm::vec2 xy) {
        if (xy.x < 0 || xy.y < 0) return std::nullopt;
        const glm::ivec2 cell{int(xy.x) / T, int(xy.y) / T};
        if (cell.x >= map.size().x || cell.y >= map.size().y) return std::nullopt;
        return obskur::world::surfaceZ(map, cell, xy);
    }

    void addCrate(Engine& engine, glm::vec3 corner, glm::ivec3 box) {
        const glm::ivec2 size = obskur::render::blockPropImageSize(box);
        obskur::assets::Image image(size.x, size.y);
        const auto palette = devart::palette();
        // Dirt shades from the devart palette: light top, mid south face, dark east face.
        const glm::u8vec4 shades[3] = {palette[11], palette[10], palette[9]};
        for (int y = 0; y < size.y; ++y) {
            for (int x = 0; x < size.x; ++x) {
                const auto s = obskur::render::blockPropSurfaceAt(box, {x, y});
                if (s == obskur::render::BlockSurface::None) continue;
                const bool plank = (x + 2 * y) % 8 < 1;
                image.set(x, y, plank ? palette[8] : shades[static_cast<int>(s)]);
            }
        }
        const auto parts = obskur::render::splitBlockProp(image, box);
        AtlasRegion regions[3];
        for (int i = 0; i < 3; ++i) {
            const auto r = engine.atlas().add(parts[std::size_t(i)]);
            if (!r) return;
            regions[i] = *r;
        }
        for (const DebugSprite& s :
             obskur::blockProp(corner, box, regions[0], regions[1], regions[2])) {
            engine.debugSprites().push_back(s);
        }
    }

    void build(Engine& engine) {
        const devart::Output art = devart::generate(devart::kDefaultSeed);
        const std::vector<obskur::assets::Image> sheets{art.terrain, art.character};
        const auto regions = engine.atlas().add(sheets);
        if (!regions[0] || !regions[1]) {
            obskur::log::error("demo_m2: could not add the devart sheets to the atlas");
            return;
        }
        for (const char* name : kTileNames) {
            const devart::TerrainTile* t = devart::findTerrainTile(art, name);
            AtlasRegion r = *regions[0];
            if (t != nullptr) {
                r.pos += t->pos;
                r.size = r.capacity = t->size;
            } else {
                obskur::log::error("demo_m2: devart has no terrain tile '{}'", name);
                r.size = r.capacity = {0, 0};
            }
            tiles.push_back(r);
        }
        character = *regions[1];
        engine.setTerrain(buildMap(), style(), tiles);
        const TileMap& map = *engine.terrainMap();

        addCrate(engine, {64.0f, 400.0f, 0.0f}, {24, 16, 16});
        addCrate(engine, {96.0f, 396.0f, 0.0f}, {16, 16, 12});
        addCrate(engine, {200.0f, 160.0f, 16.0f}, {16, 16, 16}); // on the plateau

        auto& sprites = engine.debugSprites();
        for (int i = 0; i < kWalkers; ++i) {
            Walker w{.xy = {0.0f, 0.0f},
                     .dir = static_cast<int>(next() % 4),
                     .turnIn = static_cast<int>(30 + next() % 120),
                     .sprite = sprites.size()};
            do {
                w.xy = {float(T + next() % std::uint32_t((kMapCells.x - 2) * T)),
                        float(T + next() % std::uint32_t((kMapCells.y - 2) * T))};
            } while (!groundAt(map, w.xy));
            walkers.push_back(w);
            sprites.push_back({});
        }
        obskur::log::info("demo_m2: {}×{} cells in {} chunks, {} sprites, {} atlas pages",
                          kMapCells.x, kMapCells.y, map.chunkCount().x * map.chunkCount().y,
                          sprites.size(), engine.atlas().pageCount());
    }

    // What the terrain shows at projected pixel p, as one line.
    static std::string describe(const Engine& engine, glm::ivec2 p) {
        const auto pick = engine.terrain().pick(p, engine.atlas());
        if (!pick) return std::format("pixel ({}, {}): nothing", p.x, p.y);
        const glm::vec3 w = pick->world;
        return std::format("pixel ({}, {}): {} of cell ({}, {}), level {}, nearness {:.1f}, "
                           "world ({:.1f}, {:.1f}, {:.1f})",
                           p.x, p.y, surfaceName(pick->quad.surface), pick->quad.cell.x,
                           pick->quad.cell.y, pick->quad.level, pick->nearness, w.x, w.y, w.z);
    }

    void step(Engine& engine, double dt) {
        ++steps;
        const TileMap& map = *engine.terrainMap();
        constexpr float kSpeed = 20.0f; // world pixels per second
        static constexpr glm::vec2 kDirs[] = {{0, 1}, {-1, 0}, {1, 0}, {0, -1}};
        auto& sprites = engine.debugSprites();
        const int frame = static_cast<int>((steps * 1000 / 60 / devart::kCharacterFrameMs) % 4);
        for (Walker& w : walkers) {
            if (--w.turnIn <= 0) {
                w.dir = static_cast<int>(next() % 4);
                w.turnIn = static_cast<int>(30 + next() % 120);
            }
            const float z = groundAt(map, w.xy).value_or(0.0f);
            // Walk on unless the ground ahead is a hole, off the map or a cliff (more than a
            // quarter level up or down); ramps and stairs change height gradually.
            const glm::vec2 ahead = w.xy + kDirs[w.dir] * 6.0f;
            const std::optional<float> za = groundAt(map, ahead);
            if (!za || std::abs(*za - z) > 4.0f) {
                w.dir = static_cast<int>(next() % 4);
            } else {
                w.xy += kDirs[w.dir] * kSpeed * static_cast<float>(dt);
            }
            const glm::vec3 foot{w.xy, groundAt(map, w.xy).value_or(z)};
            DebugSprite& s = sprites[w.sprite];
            s = obskur::billboardSprite(
                foot, {devart::kCharacterFrame.x / 2, devart::kCharacterFrame.y - 1},
                characterFrame(w.dir, frame));
        }

        // The camera drifts over the map: its projected centre is (0, 384).
        const double t = static_cast<double>(steps) / 60.0;
        const glm::vec2 view = glm::vec2(engine.outputLayout().targetSize);
        const glm::vec2 centre{0.0f, float(kMapCells.x * T) / 2.0f};
        const glm::vec2 reach{220.0f, 140.0f};
        const glm::vec2 offset{static_cast<float>(std::cos(t * 0.04 * std::numbers::pi)),
                               static_cast<float>(std::sin(t * 0.06 * std::numbers::pi))};
        engine.camera().position = centre + offset * reach - view * 0.5f;

        // The overlay line: what is under the cursor (the last frame's camera).
        const glm::ivec2 origin = engine.cameraView().origin;
        if (const auto cursor = engine.cursorTargetPixel()) {
            engine.setOverlayNote("Cursor " + describe(engine, origin + *cursor));
        } else {
            engine.setOverlayNote("Cursor outside the view");
        }
        // Once a second, the log reports what the view's centre shows (the camera just set).
        if (steps % 60 == 0) {
            const glm::vec2 mid = engine.camera().position + view * 0.5f;
            obskur::log::info("demo_m2: centre {}", describe(engine, glm::ivec2(glm::floor(mid))));
        }
    }
};

} // namespace

obskur::AppDesc obskurMain(std::span<char*> /*args*/) {
    auto demo = std::make_shared<Demo>();
    return {
        .title = "ObskurEngine demo M2",
        .window = {.width = 1280, .height = 720},
        .clearColor = {0.11f, 0.09f, 0.16f, 1.0f}, // dusk violet
        .render = {},
        .start =
            [demo](Engine& engine) {
                demo->build(engine);
                engine.setFixedUpdateHook([demo, &engine](double dt) { demo->step(engine, dt); });
                demo->step(engine, 0.0); // place the camera and walkers for the first frame
            },
    };
}
