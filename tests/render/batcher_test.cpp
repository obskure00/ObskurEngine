// The instanced quad batcher (roadmap M1.4, ARCHITECTURE.md §9.3): the texel-integrity golden
// (random placements, flips and page mixes reproduce the source texels exactly), the 10k-sprite
// draw-call budget of M1's acceptance (§22), tints, and the persistent grow-only instance buffer.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "render/quad.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ostream> // doctest prints the captured std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace {

namespace gfx = obskur::gfx;
using obskur::DebugSprite;
using obskur::Engine;
using obskur::assets::Image;
using obskur::render::AtlasRegion;
using obskur::render::FlipX;
using obskur::render::FlipY;
using obskur::test::kFrameHeight;
using obskur::test::kFrameWidth;
using obskur::test::makeRenderEngine;
using obskur::test::RenderEngineDesc;

constexpr glm::vec4 kDuskViolet{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kDuskViolet8{28, 23, 41, 255};

// A small deterministic generator (the same numbers on every platform, unlike <random>'s
// distributions).
struct Lcg {
    std::uint32_t state;
    std::uint32_t next() {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    }
    int range(int lo, int hi) { // [lo, hi]
        return lo + static_cast<int>(next() % static_cast<std::uint32_t>(hi - lo + 1));
    }
};

// Every texel differs from its neighbours, so a one-texel shift or a wrong flip shows up. A
// transparent diagonal notch makes the image asymmetric, and a few texels carry partial alpha
// on either side of the 0.5 cutoff (§9.6): 90 is discarded, 160 is opaque.
Image makeImage(int w, int h, int seed) {
    Image image(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const auto r = static_cast<std::uint8_t>((seed * 53 + x * 17 + y * 3) & 0xFF);
            const auto g = static_cast<std::uint8_t>((seed * 29 + y * 23 + x * 5) & 0xFF);
            const auto b = static_cast<std::uint8_t>((seed * 71 + (x ^ y) * 11) & 0xFF);
            const auto a = static_cast<std::uint8_t>(
                x + y == 0 ? 255
                           : ((x * 7 + y) % 13 == 0 ? 90 : ((x + 3 * y) % 11 == 0 ? 160 : 255)));
            image.set(x, y, {r, g, b, a});
        }
    }
    for (int y = 0; y < h / 3; ++y) {
        for (int x = w - 1 - y; x < w; ++x) image.set(x, y, {0, 0, 0, 0});
    }
    return image;
}

// The CPU reference for one sprite: every opaque texel (alpha ≥ 0.5, §9.6) lands on one pixel,
// mirrored by the flip bits and multiplied by the tint, clipped to the frame. The frame is opaque:
// the G-buffer keeps the material id in alpha and the resolve writes 1 (§9.6, roadmap M5.1).
void composite(Image& frame, const Image& image, const DebugSprite& s) {
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            const int px = s.pos.x + x;
            const int py = s.pos.y + y;
            if (px < 0 || py < 0 || px >= frame.width || py >= frame.height) continue;
            const int tx = (s.flip & FlipX) ? image.width - 1 - x : x;
            const int ty = (s.flip & FlipY) ? image.height - 1 - y : y;
            const glm::u8vec4 t = image.at(tx, ty);
            if (!obskur::assets::isOpaque(t)) continue;
            glm::u8vec4 c{};
            for (int i = 0; i < 3; ++i) {
                c[i] = static_cast<std::uint8_t>(std::lround(t[i] * s.tint[i] / 255.0));
            }
            c.a = 255;
            frame.set(px, py, c);
        }
    }
}

struct Scene {
    std::vector<Image> images;
    std::vector<AtlasRegion> regions;
};

Scene addImages(Engine& engine, int count, int minSize, int maxSize, std::uint32_t seed) {
    Lcg rng{seed};
    Scene scene;
    for (int i = 0; i < count; ++i) {
        // Separate statements: the evaluation order of function arguments is unspecified, and
        // GCC and Clang differ.
        const int w = rng.range(minSize, maxSize);
        const int h = rng.range(minSize, maxSize);
        scene.images.push_back(makeImage(w, h, i + 1));
    }
    const auto regions = engine.atlas().add(scene.images);
    for (const auto& r : regions) {
        REQUIRE(r.has_value());
        scene.regions.push_back(*r);
    }
    return scene;
}

void requireMatch(const Image& actual, const Image& expected, int tolerance) {
    const auto diff = obskur::test::compareImages(actual, expected, tolerance);
    CHECK_MESSAGE(diff.matches(), obskur::test::describe(diff, actual, expected, tolerance));
}

} // namespace

TEST_CASE("golden: texel integrity, random placements reproduce source texels exactly") {
    // Small pages, so the sprites mix several texture-array layers in one draw.
    auto engine =
        makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet, .atlasPageSize = 64});
    const Scene scene = addImages(*engine, 40, 1, 37, 7);
    CHECK(engine->atlas().pageCount() >= 3);

    // 400 sprites anywhere from fully off the left/top edge to fully off the right/bottom one,
    // with every flip combination; later sprites cover earlier ones (painter's order).
    Lcg rng{2026};
    Image expected(kFrameWidth, kFrameHeight, kDuskViolet8);
    std::size_t culled = 0;
    for (int i = 0; i < 400; ++i) {
        const auto k = static_cast<std::size_t>(rng.range(0, 39));
        const DebugSprite s{
            .pos = {rng.range(-40, kFrameWidth + 2), rng.range(-40, kFrameHeight + 2)},
            .region = scene.regions[k],
            .flip = static_cast<std::uint8_t>(rng.range(0, 3))};
        engine->debugSprites().push_back(s);
        composite(expected, scene.images[k], s);
        if (!obskur::render::visibleIn(s.pos, s.region.size, {kFrameWidth, kFrameHeight})) ++culled;
    }
    CHECK(culled > 0);

    gfx::resetDebugCounters();
    REQUIRE(engine->step(1));
    const Image& target = engine->lastTarget();
    requireMatch(target, expected, 0);
    CHECK(gfx::debugCounters().errors == 0);

    const obskur::RenderStats& stats = engine->renderStats();
    CHECK(stats.sprites == 400);
    CHECK(stats.culled == culled);
    CHECK(stats.quads == 400 - culled);
    CHECK(stats.drawCalls == 1);

    const auto result = obskur::test::checkGolden("texel_integrity", target, 0,
                                                  obskur::test::defaultGoldenConfig());
    if (result.passed && !result.message.empty()) MESSAGE(result.message); // update mode
    CHECK_MESSAGE(result.passed, result.message);
}

TEST_CASE("10k sprites draw in at most 3 draw calls and match the CPU reference") {
    // M1 acceptance (§22): a 10k-sprite scene in ≤ 3 draw calls, here over several atlas pages.
    auto engine =
        makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet, .atlasPageSize = 64});
    const Scene scene = addImages(*engine, 64, 4, 16, 11);
    CHECK(engine->atlas().pageCount() >= 2);

    Lcg rng{10000};
    Image expected(kFrameWidth, kFrameHeight, kDuskViolet8);
    for (int i = 0; i < 10000; ++i) {
        const auto k = static_cast<std::size_t>(rng.range(0, 63));
        const DebugSprite s{
            .pos = {rng.range(-3, kFrameWidth - 16), rng.range(-3, kFrameHeight - 16)},
            .region = scene.regions[k],
            .flip = static_cast<std::uint8_t>(rng.range(0, 3))};
        engine->debugSprites().push_back(s);
        composite(expected, scene.images[k], s);
    }

    REQUIRE(engine->step(1));
    const obskur::RenderStats& stats = engine->renderStats();
    MESSAGE("10k sprites: " << stats.quads << " quads in " << stats.drawCalls << " draw calls");
    CHECK(stats.quads == 10000);
    CHECK(stats.drawCalls <= 3);
    CHECK(stats.instanceCapacity >= 10000);
    requireMatch(engine->lastTarget(), expected, 0);
}

TEST_CASE("tints multiply texels, and white leaves them exact") {
    auto engine = makeRenderEngine(kDuskViolet);
    const Scene scene = addImages(*engine, 6, 10, 30, 5);

    const glm::u8vec4 tints[] = {{255, 255, 255, 255}, {255, 128, 0, 255},   {64, 200, 255, 255},
                                 {0, 0, 0, 255},       {255, 255, 255, 128}, {17, 99, 230, 255}};
    Image expected(kFrameWidth, kFrameHeight, kDuskViolet8);
    for (std::size_t i = 0; i < 6; ++i) {
        const DebugSprite s{.pos = {10 + static_cast<int>(i) * 50, 20 + static_cast<int>(i) * 15},
                            .region = scene.regions[i],
                            .flip = static_cast<std::uint8_t>(i % 4),
                            .tint = tints[i]};
        engine->debugSprites().push_back(s);
        composite(expected, scene.images[i], s);
    }
    REQUIRE(engine->step(1));
    // unorm8 → float → multiply → unorm8 may round one step differently from the CPU.
    requireMatch(engine->lastTarget(), expected, 1);
}

TEST_CASE("the instance buffer is persistent and only grows") {
    auto engine = makeRenderEngine(kDuskViolet);
    const Scene scene = addImages(*engine, 4, 4, 8, 3);
    const auto fill = [&](int n) {
        engine->debugSprites().clear();
        for (int i = 0; i < n; ++i) {
            engine->debugSprites().push_back(
                {.pos = {i % 300, (i / 300) % 170},
                 .region = scene.regions[static_cast<std::size_t>(i % 4)]});
        }
    };

    fill(10);
    REQUIRE(engine->step(1));
    const obskur::RenderStats small = engine->renderStats();
    CHECK(small.quads == 10);
    CHECK(small.instanceGrowths == 0); // the initial buffer holds a small scene

    fill(5000);
    REQUIRE(engine->step(1));
    const obskur::RenderStats big = engine->renderStats();
    CHECK(big.quads == 5000);
    CHECK(big.instanceCapacity >= 5000);
    CHECK(big.instanceGrowths == 1); // one jump to the next power of two

    // Smaller and equal frames reuse the buffer: no shrinking, no further growth.
    fill(10);
    REQUIRE(engine->step(1));
    CHECK(engine->renderStats().instanceCapacity == big.instanceCapacity);
    for (int frame = 0; frame < 3; ++frame) {
        fill(5000);
        REQUIRE(engine->step(1));
        CHECK(engine->renderStats().instanceCapacity == big.instanceCapacity);
        CHECK(engine->renderStats().instanceGrowths == 1);
    }

    // An empty frame draws nothing.
    engine->debugSprites().clear();
    REQUIRE(engine->step(1));
    CHECK(engine->renderStats().quads == 0);
    CHECK(engine->renderStats().drawCalls == 0);
}
