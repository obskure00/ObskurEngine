#include "gfx/texture_memory.hpp"
#include "render/output.hpp"
// The low-resolution target and the upscale pass (roadmap M1.2, ARCHITECTURE.md §9.12). Integer
// scales must copy every target texel to an exact s×s block, with letterbox bars or an expanded
// target around it; fit goes through sharp-bilinear. Goldens read the target before the upscale,
// so the same golden passes whatever the window size and scale mode.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "render/output_scale.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <ostream> // doctest prints the captured std::string through operator<<
#include <string>

namespace {

using obskur::DebugRect;
using obskur::Engine;
using obskur::ScaleMode;
using obskur::assets::Image;
using obskur::render::OutputLayout;
using obskur::render::WindowRect;
using obskur::test::makeRenderEngine;
using obskur::test::RenderEngineDesc;

constexpr glm::vec4 kDuskViolet{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::vec4 kAmber{230.0f / 255, 168.0f / 255, 46.0f / 255, 1.0f};
constexpr glm::vec4 kWhite{1.0f, 1.0f, 1.0f, 1.0f};
constexpr glm::vec4 kRed{204.0f / 255, 51.0f / 255, 51.0f / 255, 1.0f};
constexpr glm::vec4 kBlue{51.0f / 255, 102.0f / 255, 204.0f / 255, 1.0f};
constexpr glm::vec4 kGreen{51.0f / 255, 204.0f / 255, 102.0f / 255, 1.0f};
constexpr glm::u8vec4 kBar{0, 0, 0, 255};

constexpr glm::ivec2 kSmallBase{64, 36};

void requireGolden(const char* name, const Image& image, int tolerance) {
    const auto result =
        obskur::test::checkGolden(name, image, tolerance, obskur::test::defaultGoldenConfig());
    if (result.passed && !result.message.empty()) MESSAGE(result.message); // update mode
    CHECK_MESSAGE(result.passed, result.message);
}

// Pixel-art test content in a 64×36 base: single pixels in the corners, a 1 px line, a 1 px
// checkerboard and a solid block, so any blur or off-by-one in the upscale shows.
void addPattern(Engine& engine) {
    auto& rects = engine.debugRects();
    rects.push_back({.pos = {3, 2}, .size = {10, 6}, .color = kAmber});
    rects.push_back({.pos = {0, 0}, .size = {1, 1}, .color = kWhite});
    rects.push_back({.pos = {63, 0}, .size = {1, 1}, .color = kRed});
    rects.push_back({.pos = {0, 35}, .size = {1, 1}, .color = kBlue});
    rects.push_back({.pos = {63, 35}, .size = {1, 1}, .color = kWhite});
    rects.push_back({.pos = {30, 0}, .size = {1, 36}, .color = kBlue});
    for (int y = 0; y < 8; ++y) {
        for (int x = (y % 2); x < 8; x += 2) {
            rects.push_back({.pos = {40 + x, 10 + y}, .size = {1, 1}, .color = kGreen});
        }
    }
}

// The window the integer upscale must produce: window pixel (x, y) inside dest shows target
// pixel floor((p − dest.pos) / s); everything else is a letterbox bar.
Image nearestUpscale(const Image& target, const OutputLayout& layout, glm::ivec2 window) {
    Image out(window.x, window.y, kBar);
    const WindowRect& d = layout.dest;
    const int s = layout.integerScale;
    for (int y = std::max(0, d.pos.y); y < std::min(window.y, d.pos.y + d.size.y); ++y) {
        for (int x = std::max(0, d.pos.x); x < std::min(window.x, d.pos.x + d.size.x); ++x) {
            out.set(x, y, target.at((x - d.pos.x) / s, (y - d.pos.y) / s));
        }
    }
    return out;
}

// The window must be an exact integer upscale of the target, with bars outside dest.
void checkExactUpscale(const Engine& engine) {
    const OutputLayout& layout = engine.outputLayout();
    REQUIRE(layout.exact());
    REQUIRE(engine.lastTarget().width == layout.targetSize.x);
    REQUIRE(engine.lastTarget().height == layout.targetSize.y);
    const Image expected = nearestUpscale(engine.lastTarget(), layout, engine.framebufferSize());
    const obskur::test::ImageDiff diff =
        obskur::test::compareImages(engine.lastFrame(), expected, 0);
    CHECK_MESSAGE(diff.matches(),
                  obskur::test::describe(diff, engine.lastFrame(), expected, /*tolerance=*/0));
}

} // namespace

TEST_CASE("goldens read the target before the upscale, whatever the window and scale mode") {
    for (ScaleMode mode : {ScaleMode::IntegerLetterbox, ScaleMode::IntegerExpand, ScaleMode::Fit}) {
        CAPTURE(std::string(obskur::render::scaleModeName(mode)));
        // The clear_and_rect scene in a window twice the size of its target.
        auto engine = makeRenderEngine(RenderEngineDesc{
            .clearColor = kDuskViolet,
            .window = {2 * obskur::test::kFrameWidth, 2 * obskur::test::kFrameHeight},
            .scaleMode = mode,
        });
        engine->debugRects().push_back({.pos = {40, 30}, .size = {96, 64}, .color = kAmber});
        REQUIRE(engine->step(1));

        CHECK(engine->outputLayout().integerScale == 2);
        requireGolden("clear_and_rect", engine->lastTarget(), 1);
        checkExactUpscale(*engine);
    }
}

TEST_CASE("integer-letterbox copies each texel to an exact block between black bars") {
    // 300×180 fits 64×36 four times (256×144), leaving 44 px across and 36 px down for bars.
    auto engine = makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet,
                                                    .window = {300, 180},
                                                    .resolution = kSmallBase,
                                                    .scaleMode = ScaleMode::IntegerLetterbox});
    addPattern(*engine);
    REQUIRE(engine->step(1));

    const OutputLayout& layout = engine->outputLayout();
    CHECK(layout.targetSize == kSmallBase);
    CHECK(layout.integerScale == 4);
    CHECK(layout.dest == WindowRect{{22, 18}, {256, 144}});
    checkExactUpscale(*engine);

    // Spot checks in window pixels: the corner texels and the bars beside them.
    const Image& frame = engine->lastFrame();
    CHECK(frame.at(22, 18) == glm::u8vec4(255, 255, 255, 255));
    CHECK(frame.at(25, 21) == glm::u8vec4(255, 255, 255, 255));
    CHECK(frame.at(26, 18) == glm::u8vec4(28, 23, 41, 255));
    CHECK(frame.at(21, 18) == kBar);
    CHECK(frame.at(22, 17) == kBar);
    CHECK(frame.at(277, 161) == glm::u8vec4(255, 255, 255, 255));
    CHECK(frame.at(278, 161) == kBar);
    CHECK(frame.at(277, 162) == kBar);
}

TEST_CASE("integer-expand grows the target to fill the window at the same integer scale") {
    // 300×182 at 4×: the target grows to 75×46 and overhangs the window by 2 px vertically.
    auto engine = makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet,
                                                    .window = {300, 182},
                                                    .resolution = kSmallBase,
                                                    .scaleMode = ScaleMode::IntegerExpand});
    addPattern(*engine);
    // Content beyond the base size shows only because the target grew.
    engine->debugRects().push_back({.pos = {70, 40}, .size = {5, 6}, .color = kRed});
    REQUIRE(engine->step(1));

    const OutputLayout& layout = engine->outputLayout();
    CHECK(layout.integerScale == 4);
    CHECK(layout.targetSize == glm::ivec2(75, 46));
    CHECK(layout.dest == WindowRect{{0, -1}, {300, 184}});
    checkExactUpscale(*engine);

    const Image& frame = engine->lastFrame();
    CHECK(frame.at(299, 181) == glm::u8vec4(204, 51, 51, 255)); // the extra red block, cropped
    for (int x = 0; x < 300; x += 13) { // no bars anywhere
        CHECK(frame.at(x, 0) != kBar);
        CHECK(frame.at(x, 181) != kBar);
    }

    // Switching mode at runtime takes effect on the next frame.
    engine->setScaleMode(ScaleMode::IntegerLetterbox);
    REQUIRE(engine->step(1));
    CHECK(engine->outputLayout().targetSize == kSmallBase);
    CHECK(engine->outputLayout().dest == WindowRect{{22, 19}, {256, 144}});
    checkExactUpscale(*engine);
}

TEST_CASE("fit draws the target at a real scale through sharp-bilinear") {
    // 300×180 holds 64×36 at 4.6875×: 300×169, with a 5 px bar on top and a 6 px bar below.
    auto engine = makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet,
                                                    .window = {300, 180},
                                                    .resolution = kSmallBase,
                                                    .scaleMode = ScaleMode::Fit});
    addPattern(*engine);
    REQUIRE(engine->step(1));

    const OutputLayout& layout = engine->outputLayout();
    CHECK(layout.targetSize == kSmallBase);
    CHECK_FALSE(layout.exact());
    CHECK(layout.dest == WindowRect{{0, 5}, {300, 169}});

    const Image& frame = engine->lastFrame();
    const Image& target = engine->lastTarget();
    for (int x = 0; x < 300; ++x) {
        for (int y : {0, 4, 174, 179}) CHECK(frame.at(x, y) == kBar);
    }

    // Sharp, not blurred: the window pixel at the centre of every texel shows that texel
    // exactly; only pixels on texel edges may blend.
    int blended = 0;
    for (int ty = 0; ty < kSmallBase.y; ++ty) {
        for (int tx = 0; tx < kSmallBase.x; ++tx) {
            const int x = int((float(tx) + 0.5f) * layout.scale.x);
            const int y = layout.dest.pos.y + int((float(ty) + 0.5f) * layout.scale.y);
            if (frame.at(x, y) != target.at(tx, ty)) ++blended;
        }
    }
    CHECK(blended == 0);

    requireGolden("upscale_fit", frame, 2);
}

TEST_CASE("texture memory releases both output targets when changing resolutions") {
    auto engine = obskur::test::makeRenderEngine(glm::vec4{0, 0, 0, 1});
    const auto& memory = obskur::gfx::textureMemory();
    const auto base = memory.current;
    std::string error;
    auto output = obskur::render::Output::create(&error);
    REQUIRE_MESSAGE(output, error);
    for (int i = 0; i < 3; ++i) {
        for (auto width : {240, 640, 1280}) {
            const int height = width * 9 / 16;
            output->ensureTarget({width, height});
            CHECK(memory.current == base + static_cast<std::uint64_t>(width * height) * 8);
        }
    }
    output.reset();
    CHECK(memory.current == base);
}
