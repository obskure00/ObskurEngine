// Wind sway (roadmap M8.2, ARCHITECTURE.md §11): swaying sprites are sheared row by row in whole
// pixels, the bottom row fixed and the top leaning furthest, so every texel keeps its colour and
// clusters keep their shape (texel integrity).

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "sim/fx/wind.hpp"
#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace {

using obskur::assets::Image;

constexpr glm::vec4 kSky{20.0f / 255, 24.0f / 255, 36.0f / 255, 1.0f};
constexpr glm::u8vec4 kSkyByte{20, 24, 36, 255};
constexpr glm::ivec2 kSize{12, 24};

// A tree: every texel a different colour, so any shift is visible, with a trunk and a ragged
// crown (transparent corners) like real foliage.
Image tree() {
    Image image(kSize.x, kSize.y, {0, 0, 0, 0});
    for (int y = 0; y < kSize.y; ++y) {
        for (int x = 0; x < kSize.x; ++x) {
            const bool trunk = y >= 16 && x >= 5 && x < 7;
            const bool crown = y < 16 && !((x + y) % 7 == 0 && (x < 2 || x > 9));
            if (!trunk && !crown) continue;
            image.set(x, y,
                      {static_cast<std::uint8_t>(40 + x * 16),
                       static_cast<std::uint8_t>(60 + y * 7),
                       static_cast<std::uint8_t>(trunk ? 30 : 90), 255});
        }
    }
    return image;
}

struct Forest {
    std::unique_ptr<obskur::Engine> engine;
    std::vector<entt::entity> trees;
};

// Unlit, so the drawn colours are the art's. Trees stand in a row along x.
Forest forest(float sway, int count, float gust) {
    Forest f;
    f.engine = obskur::test::makeRenderEngine(kSky);
    obskur::test::setCameraTopLeft(*f.engine, {-160.0f, -90.0f});
    obskur::gfx::resetDebugCounters();
    obskur::scene::Environment& env = f.engine->scene().environment();
    env.lit = false;
    env.windX = 20.0f;
    env.windY = 0.0f;
    env.windGust = gust;
    env.windGustHz = 0.5f;
    env.windGustScale = 48.0f;
    env.windSway = 5.0f; // 4 pixels of lean per unit of sway without gusts
    const std::uint32_t image = f.engine->addSpriteImage("test/tree", tree(), nullptr);
    REQUIRE(image != ~std::uint32_t{0});
    for (int i = 0; i < count; ++i) {
        const float x = -48.0f + 24.0f * float(i);
        const auto e = f.engine->scene().spawn({x, -x, 0.0f}); // across the screen
        f.engine->scene().registry().emplace<obskur::scene::Sprite>(
            e, obskur::scene::Sprite{.image = image, .pivot = {6, 23}, .sway = sway});
        f.trees.push_back(e);
    }
    return f;
}

// The horizontal shift that maps row y of `ref` onto row y of `out` exactly, within ±8 pixels.
std::optional<int> rowShift(const Image& ref, const Image& out, int y) {
    for (int k = -8; k <= 8; ++k) {
        bool same = true;
        bool any = false;
        for (int x = 0; x < ref.width && same; ++x) {
            const int sx = x - k;
            const glm::u8vec4 want = sx >= 0 && sx < ref.width ? ref.at(sx, y) : kSkyByte;
            same = out.at(x, y) == want;
            any = any || want != kSkyByte;
        }
        if (same && any) return k;
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("sway shifts each row by whole pixels: none at the base, the full lean at the top") {
    Forest still = forest(0.0f, 1, 0.0f);
    REQUIRE(still.engine->step(1));
    const Image ref = still.engine->lastTarget();
    still.engine.reset();
    Forest bent = forest(1.0f, 1, 0.0f); // a steady 4-pixel lean to the right
    REQUIRE(bent.engine->step(1));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const Image& out = bent.engine->lastTarget();

    // The rows the tree covers, top to bottom.
    std::vector<int> rows;
    for (int y = 0; y < ref.height; ++y) {
        for (int x = 0; x < ref.width; ++x) {
            if (ref.at(x, y) != kSkyByte) {
                rows.push_back(y);
                break;
            }
        }
    }
    REQUIRE(rows.size() == std::size_t(kSize.y));
    std::vector<int> shifts;
    for (const int y : rows) {
        const auto k = rowShift(ref, out, y);
        REQUIRE_MESSAGE(k.has_value(), "row ", y, " is not a whole-pixel shift of the still row");
        shifts.push_back(*k);
    }
    CHECK(shifts.front() == 4); // the top row leans the full 4 pixels
    CHECK(shifts.back() == 0);  // the base stays on its foot
    for (std::size_t i = 1; i < shifts.size(); ++i) CHECK(shifts[i] <= shifts[i - 1]);
    // Every colour drawn is one of the art's: nothing blended or resampled.
    std::set<std::uint32_t> art;
    for (int y = 0; y < ref.height; ++y)
        for (int x = 0; x < ref.width; ++x) {
            const glm::u8vec4 c = ref.at(x, y);
            art.insert(std::uint32_t(c.r) | std::uint32_t(c.g) << 8 | std::uint32_t(c.b) << 16);
        }
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) {
            const glm::u8vec4 c = out.at(x, y);
            CHECK(art.count(std::uint32_t(c.r) | std::uint32_t(c.g) << 8 |
                            std::uint32_t(c.b) << 16) == 1u);
        }
}

TEST_CASE("golden: a row of trees sways in gusts, out of step") {
    Forest f = forest(1.0f, 5, 0.6f);
    REQUIRE(f.engine->step(30));
    CHECK(obskur::gfx::debugCounters().errors == 0);
    const Image out = f.engine->lastTarget();
    const auto golden =
        obskur::test::checkGolden("sway", out, 0, obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    // Gusts reach the trees at different moments: their tops lean by different whole pixels.
    std::set<int> leans;
    const auto& reg = f.engine->scene().registry();
    for (const entt::entity e : f.trees) {
        const auto& t = reg.get<obskur::scene::Transform>(e);
        const float lean = obskur::fx::swayAt(f.engine->scene().environment(), {t.x, t.y},
                                              double(f.engine->scene().stepCount()) / 60.0);
        leans.insert(static_cast<int>(std::floor(lean + 0.5f)));
    }
    CHECK(leans.size() >= 2u);
    // Half a second later the wind has moved them.
    REQUIRE(f.engine->step(30));
    CHECK(f.engine->lastTarget().pixels != out.pixels);
}
