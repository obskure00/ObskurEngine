// demo_m1 (roadmap M1.6): the M1 demo. A 120×80-tile field and 400 walking characters, all
// devart (seed 1), 10,000 sprites in total, scrolled by the camera along a slow loop. Every frame
// is drawn by the instanced quad batcher; the log and the F1 overlay report the draw calls.
//
//   demo_m1 [--camera-mode pixel|smooth] [--scale-mode ...] [--frames N] [--hidden]

#include <obskur/obskur.hpp>

#include "app/engine.hpp"
#include "core/log.hpp"
#include "render/atlas.hpp"
#include "tools/devart/devart.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <numbers>
#include <span>
#include <vector>

namespace {

using obskur::DebugSprite;
using obskur::Engine;
using obskur::render::AtlasRegion;
namespace devart = obskur::devart;

constexpr glm::ivec2 kWorldTiles{120, 80};
constexpr int kCharacters = 400;
constexpr int kTile = devart::kTileSize;
constexpr glm::ivec2 kWorldSize = kWorldTiles * kTile;

// A deterministic hash of a tile coordinate, for picking tiles.
std::uint32_t hash(int x, int y, std::uint32_t salt) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 0x9E3779B1u ^
                      static_cast<std::uint32_t>(y) * 0x85EBCA77u ^ salt * 0xC2B2AE3Du;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    return h;
}

struct Walker {
    glm::vec2 pos;   // feet, world pixels
    int dir = 0;     // 0 down, 1 left, 2 right, 3 up (devart sheet rows)
    int turnIn = 0;  // steps until the next change of direction
    std::size_t sprite = 0;
};

struct Demo {
    std::array<AtlasRegion, 12> tiles{};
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

    // Tile index into devart's list: water lakes, stone plazas, dirt paths, grass and flowers.
    static std::size_t tileAt(int x, int y) {
        const std::uint32_t h = hash(x, y, 7);
        const int lakeX = (x / 24) * 24 + 12;
        const int lakeY = (y / 20) * 20 + 10;
        const int dx = x - lakeX;
        const int dy = y - lakeY;
        if ((x / 24 + y / 20) % 3 == 0 && dx * dx + dy * dy * 2 < 30) return 10 + (h & 1);
        if ((x / 24 + y / 20) % 3 == 1 && std::abs(dx) < 4 && std::abs(dy) < 3) return 8 + (h & 1);
        if (x % 24 == 3 || y % 20 == 15) return 6 + (h & 1);
        if (h % 23 == 0) return 4 + ((h >> 8) & 1);
        return (h >> 4) & 3;
    }

    void build(Engine& engine) {
        const devart::Output art = devart::generate(devart::kDefaultSeed);
        const std::vector<obskur::assets::Image> sheets{art.tiles, art.character};
        const auto regions = engine.atlas().add(sheets);
        if (!regions[0] || !regions[1]) {
            obskur::log::error("demo_m1: could not add the devart sheets to the atlas");
            return;
        }
        for (std::size_t i = 0; i < tiles.size(); ++i) {
            AtlasRegion r = *regions[0];
            r.pos += art.tileList[i].pos;
            r.size = r.capacity = {kTile, kTile};
            tiles[i] = r;
        }
        character = *regions[1];

        auto& sprites = engine.debugSprites();
        sprites.reserve(static_cast<std::size_t>(kWorldTiles.x * kWorldTiles.y + kCharacters));
        for (int y = 0; y < kWorldTiles.y; ++y) {
            for (int x = 0; x < kWorldTiles.x; ++x) {
                sprites.push_back({.pos = {x * kTile, y * kTile}, .region = tiles[tileAt(x, y)]});
            }
        }
        for (int i = 0; i < kCharacters; ++i) {
            Walker w{.pos = {static_cast<float>(next() % static_cast<std::uint32_t>(kWorldSize.x)),
                             static_cast<float>(next() % static_cast<std::uint32_t>(kWorldSize.y))},
                     .dir = static_cast<int>(next() % 4),
                     .turnIn = static_cast<int>(30 + next() % 120),
                     .sprite = sprites.size()};
            walkers.push_back(w);
            sprites.push_back({.pos = {}, .region = characterFrame(w.dir, 0)});
        }
        obskur::log::info("demo_m1: {} sprites ({} tiles, {} characters) on {} atlas pages",
                          sprites.size(), kWorldTiles.x * kWorldTiles.y, kCharacters,
                          engine.atlas().pageCount());
    }

    void step(Engine& engine, double dt) {
        ++steps;
        constexpr float kSpeed = 24.0f; // world pixels per second
        static constexpr glm::vec2 kDirs[] = {{0, 1}, {-1, 0}, {1, 0}, {0, -1}};
        auto& sprites = engine.debugSprites();
        const int frame = static_cast<int>((steps * 1000 / 60 / devart::kCharacterFrameMs) % 4);
        for (Walker& w : walkers) {
            if (--w.turnIn <= 0) {
                w.dir = static_cast<int>(next() % 4);
                w.turnIn = static_cast<int>(30 + next() % 120);
            }
            w.pos += kDirs[w.dir] * kSpeed * static_cast<float>(dt);
            // Turn around at the edges of the world.
            if (w.pos.x < 8.0f) w.dir = 2;
            if (w.pos.x > static_cast<float>(kWorldSize.x - 8)) w.dir = 1;
            if (w.pos.y < 24.0f) w.dir = 0;
            if (w.pos.y > static_cast<float>(kWorldSize.y)) w.dir = 3;
            DebugSprite& s = sprites[w.sprite];
            // Extraction snaps positions (§4.7); the pivot is the feet.
            s.pos = glm::ivec2(std::lround(w.pos.x), std::lround(w.pos.y)) -
                    glm::ivec2(devart::kCharacterFrame.x / 2, devart::kCharacterFrame.y - 1);
            s.region = characterFrame(w.dir, frame);
        }

        // The camera drifts along a slow loop over the field, in world pixels per second.
        const double t = static_cast<double>(steps) / 60.0;
        const glm::vec2 view = glm::vec2(engine.outputLayout().targetSize);
        const glm::vec2 centre = glm::vec2(kWorldSize) * 0.5f;
        const glm::vec2 reach = (glm::vec2(kWorldSize) - view) * 0.45f;
        const glm::vec2 offset{static_cast<float>(std::cos(t * 0.05 * std::numbers::pi)),
                               static_cast<float>(std::sin(t * 0.08 * std::numbers::pi))};
        engine.camera().position = centre + offset * reach; // the view's centre (§4.7)
    }
};

} // namespace

obskur::AppDesc obskurMain(std::span<char*> /*args*/) {
    auto demo = std::make_shared<Demo>();
    return {
        .title = "ObskurEngine demo M1",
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
