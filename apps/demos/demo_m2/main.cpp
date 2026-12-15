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

#include "../common/demo_terrain.hpp"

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
using obskur::world::TileMap;
namespace devart = obskur::devart;

using demo::kMapCells;
using demo::T;
constexpr int kWalkers = 16;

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
    case obskur::world::TerrainSurface::Billboard:
        return "billboard";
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
        return demo::characterFrame(character, dir, frame);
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
        const std::optional<demo::Art> art = demo::loadArt(engine);
        if (!art) return;
        tiles = art->tiles;
        character = art->character;
        engine.setTerrain(demo::buildMap(), demo::style(), tiles);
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
        const glm::vec2 centre{0.0f, float(kMapCells.x * T) / 2.0f};
        const glm::vec2 reach{220.0f, 140.0f};
        const glm::vec2 offset{static_cast<float>(std::cos(t * 0.04 * std::numbers::pi)),
                               static_cast<float>(std::sin(t * 0.06 * std::numbers::pi))};
        engine.camera().position = centre + offset * reach; // the view's centre (§4.7)

        // The overlay line: what is under the cursor (the last frame's camera).
        const glm::ivec2 origin = engine.cameraView().origin;
        if (const auto cursor = engine.cursorTargetPixel()) {
            engine.setOverlayNote("Cursor " + describe(engine, origin + *cursor));
        } else {
            engine.setOverlayNote("Cursor outside the view");
        }
        // Once a second, the log reports what the view's centre shows (the camera just set).
        if (steps % 60 == 0) {
            const glm::vec2 mid = engine.camera().position;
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
