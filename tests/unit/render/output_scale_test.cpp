// The output scale calculation (roadmap M1.2, ARCHITECTURE.md §9.12): every scale mode, high-DPI
// window sizes, windows smaller than the target, minimised windows and the window-to-target
// mapping, all headless.

#include "render/output_scale.hpp"
#include "render/quality.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <initializer_list>
#include <limits>
#include <ostream> // doctest prints std::string_view through operator<< (MSVC needs it)
#include <string_view>

namespace {

using obskur::ScaleMode;
using obskur::render::computeOutputLayout;
using obskur::render::kMaxTargetSize;
using obskur::render::OutputLayout;
using obskur::render::WindowRect;
using obskur::render::windowToTarget;

constexpr glm::ivec2 kBase{640, 360};
constexpr ScaleMode kAllModes[] = {ScaleMode::IntegerLetterbox, ScaleMode::IntegerExpand,
                                   ScaleMode::Fit};

// The target pixel under the centre of window pixel p.
glm::ivec2 targetPixel(const OutputLayout& layout, glm::ivec2 p) {
    return glm::ivec2(glm::floor(windowToTarget(layout, glm::vec2(p) + 0.5f)));
}

} // namespace

TEST_CASE("integer-letterbox keeps the base and centres the largest integer scale") {
    struct Case {
        glm::ivec2 window;
        int scale;
        WindowRect dest;
    };
    for (const Case& c : {
             Case{{640, 360}, 1, {{0, 0}, {640, 360}}}, Case{{1280, 720}, 2, {{0, 0}, {1280, 720}}},
             Case{{1366, 768}, 2, {{43, 24}, {1280, 720}}},   // odd room: the extra pixel right
             Case{{1920, 1200}, 3, {{0, 60}, {1920, 1080}}},  // 16:10 gets bars top and bottom
             Case{{2560, 1080}, 3, {{320, 0}, {1920, 1080}}}, // ultrawide gets them left and right
             Case{{3840, 2160}, 6, {{0, 0}, {3840, 2160}}}, // 4K, or 1920×1080 at 200 % DPI
             Case{{1279, 719}, 1, {{319, 179}, {640, 360}}}, // just short of 2×
         }) {
        CAPTURE(c.window);
        const OutputLayout l = computeOutputLayout(kBase, c.window, ScaleMode::IntegerLetterbox);
        CHECK(l.targetSize == kBase);
        CHECK(l.integerScale == c.scale);
        CHECK(l.scale == glm::vec2(float(c.scale)));
        CHECK(l.dest == c.dest);
        CHECK(l.exact());
    }
}

TEST_CASE("integer-expand keeps the integer scale and grows the target to fill the window") {
    struct Case {
        glm::ivec2 window;
        int scale;
        glm::ivec2 target;
        WindowRect dest;
    };
    for (const Case& c : {
             Case{{1280, 720}, 2, {640, 360}, {{0, 0}, {1280, 720}}},
             Case{{1366, 768}, 2, {683, 384}, {{0, 0}, {1366, 768}}},
             Case{{1920, 1200}, 3, {640, 400}, {{0, 0}, {1920, 1200}}}, // more world vertically
             Case{{2560, 1080}, 3, {854, 360}, {{-1, 0}, {2562, 1080}}}, // 853.3: overhang 2 px
             Case{{1367, 769}, 2, {684, 385}, {{-1, -1}, {1368, 770}}},
             Case{{3840, 2160}, 6, {640, 360}, {{0, 0}, {3840, 2160}}},
         }) {
        CAPTURE(c.window);
        const OutputLayout l = computeOutputLayout(kBase, c.window, ScaleMode::IntegerExpand);
        CHECK(l.integerScale == c.scale);
        CHECK(l.targetSize == c.target);
        CHECK(l.dest == c.dest);
        CHECK(l.exact());
    }
}

TEST_CASE("fit uses the largest real scale that fits") {
    const OutputLayout a = computeOutputLayout(kBase, {1366, 768}, ScaleMode::Fit);
    CHECK(a.targetSize == kBase);
    CHECK(a.dest == WindowRect{{0, 0}, {1365, 768}}); // 640 · 2.1333 = 1365.3
    CHECK(a.integerScale == 2);
    CHECK(a.scale.x == doctest::Approx(1365.0 / 640.0));
    CHECK(a.scale.y == doctest::Approx(768.0 / 360.0));
    CHECK_FALSE(a.exact());

    const OutputLayout b = computeOutputLayout(kBase, {1920, 1200}, ScaleMode::Fit);
    CHECK(b.dest == WindowRect{{0, 60}, {1920, 1080}}); // 3× exactly: an exact copy
    CHECK(b.exact());

    const OutputLayout c = computeOutputLayout({64, 36}, {300, 180}, ScaleMode::Fit);
    CHECK(c.dest == WindowRect{{0, 5}, {300, 169}}); // 4.6875 × 36 = 168.75
    CHECK(c.integerScale == 4);
}

TEST_CASE("windows smaller than the base crop in the integer modes and shrink in fit") {
    const OutputLayout box = computeOutputLayout(kBase, {320, 200}, ScaleMode::IntegerLetterbox);
    CHECK(box.integerScale == 1);
    CHECK(box.targetSize == kBase);
    CHECK(box.dest == WindowRect{{-160, -80}, {640, 360}});

    // Expand never shrinks the target below the base; the window's longer side still grows it.
    const OutputLayout tall = computeOutputLayout(kBase, {500, 800}, ScaleMode::IntegerExpand);
    CHECK(tall.targetSize == glm::ivec2(640, 800));
    CHECK(tall.dest == WindowRect{{-70, 0}, {640, 800}});

    const OutputLayout fit = computeOutputLayout(kBase, {320, 180}, ScaleMode::Fit);
    CHECK(fit.targetSize == kBase);
    CHECK(fit.dest == WindowRect{{0, 0}, {320, 180}});
    CHECK(fit.integerScale == 1);
    CHECK(fit.scale == glm::vec2(0.5f));
}

TEST_CASE("degenerate sizes: minimised windows, tiny bases and extreme aspect ratios") {
    for (ScaleMode mode : kAllModes) {
        for (glm::ivec2 window : {glm::ivec2(0, 0), glm::ivec2(0, 720), glm::ivec2(1280, -1)}) {
            const OutputLayout l = computeOutputLayout(kBase, window, mode);
            CHECK(l.targetSize == kBase);
            CHECK(l.dest.size == glm::ivec2(0, 0));
        }
        const OutputLayout one = computeOutputLayout({0, -5}, {3, 2}, mode);
        CHECK(one.targetSize.x >= 1);
        CHECK(one.targetSize.y >= 1);
    }

    const OutputLayout wide = computeOutputLayout({16, 9}, {10000, 9}, ScaleMode::IntegerExpand);
    CHECK(wide.targetSize == glm::ivec2(kMaxTargetSize, 9));
    CHECK(wide.dest == WindowRect{{(10000 - kMaxTargetSize) / 2, 0}, {kMaxTargetSize, 9}});
}

TEST_CASE("layout invariants hold over a sweep of window sizes") {
    for (glm::ivec2 base : {kBase, glm::ivec2(64, 36), glm::ivec2(320, 240)}) {
        for (int w = 1; w <= 2600; w += 37) {
            for (int h = 1; h <= 1500; h += 41) {
                const glm::ivec2 window{w, h};
                CAPTURE(base);
                CAPTURE(window);

                const OutputLayout box =
                    computeOutputLayout(base, window, ScaleMode::IntegerLetterbox);
                const OutputLayout exp =
                    computeOutputLayout(base, window, ScaleMode::IntegerExpand);
                const OutputLayout fit = computeOutputLayout(base, window, ScaleMode::Fit);
                const int s = box.integerScale;

                // The integer modes share the scale, the largest that fits (at least 1).
                REQUIRE(exp.integerScale == s);
                REQUIRE(s >= 1);
                if (w >= base.x && h >= base.y) {
                    REQUIRE((base.x * s <= w && base.y * s <= h));
                    REQUIRE((base.x * (s + 1) > w || base.y * (s + 1) > h));
                    // Letterbox stays inside the window.
                    REQUIRE(box.dest.pos.x >= 0);
                    REQUIRE(box.dest.pos.y >= 0);
                    REQUIRE(box.dest.pos.x + box.dest.size.x <= w);
                    REQUIRE(box.dest.pos.y + box.dest.size.y <= h);
                }
                REQUIRE(box.dest.size == base * s);

                // Expand covers the window with an overhang of less than one target pixel.
                REQUIRE(glm::all(glm::greaterThanEqual(exp.targetSize, base)));
                REQUIRE(exp.dest.size == exp.targetSize * s);
                if (w >= base.x && h >= base.y) {
                    REQUIRE(exp.dest.pos.x <= 0);
                    REQUIRE(exp.dest.pos.y <= 0);
                    REQUIRE(exp.dest.size.x - w < s);
                    REQUIRE(exp.dest.size.y - h < s);
                    REQUIRE(exp.dest.pos.x + exp.dest.size.x >= w);
                    REQUIRE(exp.dest.pos.y + exp.dest.size.y >= h);
                }

                // Fit fills one axis exactly and stays inside on the other.
                REQUIRE(fit.targetSize == base);
                REQUIRE(fit.dest.pos.x >= 0);
                REQUIRE(fit.dest.pos.y >= 0);
                REQUIRE(fit.dest.pos.x + fit.dest.size.x <= w);
                REQUIRE(fit.dest.pos.y + fit.dest.size.y <= h);
                REQUIRE((fit.dest.size.x == w || fit.dest.size.y == h));
                REQUIRE(fit.integerScale >= s);
            }
        }
    }
}

TEST_CASE("windowToTarget maps window pixels to the target pixel drawn there") {
    const OutputLayout l = computeOutputLayout(kBase, {1366, 768}, ScaleMode::IntegerLetterbox);
    CHECK(targetPixel(l, {43, 24}) == glm::ivec2(0, 0));
    CHECK(targetPixel(l, {44, 25}) == glm::ivec2(0, 0)); // the same 2×2 block
    CHECK(targetPixel(l, {45, 24}) == glm::ivec2(1, 0));
    CHECK(targetPixel(l, {1322, 743}) == glm::ivec2(639, 359));
    CHECK(targetPixel(l, {42, 24}).x < 0); // in the bar
    CHECK(targetPixel(l, {1323, 24}).x > 639);

    // Every pixel of an exact layout maps to the block it belongs to.
    const OutputLayout e = computeOutputLayout(kBase, {1367, 769}, ScaleMode::IntegerExpand);
    for (int x = 0; x < 1367; x += 7) {
        CHECK(targetPixel(e, {x, 0}).x == (x - e.dest.pos.x) / e.integerScale);
    }

    const OutputLayout f = computeOutputLayout({64, 36}, {300, 180}, ScaleMode::Fit);
    CHECK(windowToTarget(f, {0.0f, 5.0f}) == glm::vec2(0.0f, 0.0f));
    const glm::vec2 corner = windowToTarget(f, {300.0f, 174.0f});
    CHECK(corner.x == doctest::Approx(64.0));
    CHECK(corner.y == doctest::Approx(36.0));
}

TEST_CASE("scale modes have the names ARCHITECTURE.md uses") {
    using obskur::render::parseScaleMode;
    using obskur::render::scaleModeName;
    CHECK(scaleModeName(ScaleMode::IntegerLetterbox) == "integer-letterbox");
    CHECK(scaleModeName(ScaleMode::IntegerExpand) == "integer-expand");
    CHECK(scaleModeName(ScaleMode::Fit) == "fit");
    for (ScaleMode mode : kAllModes) CHECK(parseScaleMode(scaleModeName(mode)) == mode);
    CHECK_FALSE(parseScaleMode("integer").has_value());
    CHECK_FALSE(parseScaleMode("").has_value());
    CHECK(obskur::RenderDesc{}.scaleMode == ScaleMode::IntegerExpand); // the default (§9.12)
    CHECK(obskur::RenderDesc{}.resolution == glm::ivec2(240, 135));
}

TEST_CASE("framing is independent of viewport density, resize and camera mode") {
    using namespace obskur::render;
    for (glm::ivec2 base : {glm::ivec2{240, 135}, glm::ivec2{640, 360}, glm::ivec2{1280, 720}}) {
        for (auto mode : kAllModes) {
            for (glm::ivec2 window :
                 {base, glm::ivec2{1783, 975}, glm::ivec2{701, 701}, glm::ivec2{239, 131}}) {
                const auto ui = computeOutputLayout(base, window, mode);
                CHECK(worldLayout(ui, base, 0) == ui);
                const auto world = worldLayout(ui, base, 240);
                CHECK(world.dest == ui.dest);
                if (mode != ScaleMode::IntegerExpand || window == base)
                    CHECK(world.targetSize == glm::ivec2(240, 135));
                for (auto snap : {obskur::CameraMode::Pixel, obskur::CameraMode::Smooth}) {
                    const auto camera = snapCamera(
                        cameraTopLeft({-20.25f, 40.5f}, world.targetSize), world.targetSize, snap);
                    const glm::vec3 foot{40, 60, 10};
                    auto p = worldToWindow(world, camera, foot);
                    auto restored = windowToWorld(world, camera, p, foot.z);
                    REQUIRE(restored);
                    CHECK(restored->x == doctest::Approx(foot.x));
                    CHECK(restored->y == doctest::Approx(foot.y));
                    CHECK(restored->z == foot.z);
                    auto sample = windowToFramebuffer(world, camera, p + world.scale * .25f);
                    REQUIRE(sample);
                    CHECK(*sample == glm::ivec2(-20, 40) - camera.origin);
                    const auto corner = glm::vec2(world.dest.pos);
                    CHECK_FALSE(windowToWorld(world, camera, corner - glm::vec2(.1f, 0), 0));
                    CHECK_FALSE(
                        windowToFramebuffer(world, camera, corner + glm::vec2(world.dest.size)));
                }
            }
        }
    }
}

TEST_CASE("smooth picks follow integer shader rounding and skip bars and minimized windows") {
    using namespace obskur::render;
    const auto viewport = computeOutputLayout({640, 360}, {1440, 900}, ScaleMode::IntegerLetterbox);
    auto world = worldLayout(viewport, {640, 360}, 320);
    CHECK(world.targetSize == glm::ivec2(320, 180));
    REQUIRE(world.exact());
    REQUIRE(world.integerScale == 4);
    const auto camera = snapCamera({.375f, .375f}, world.targetSize, obskur::CameraMode::Smooth);
    // GL shift rounds (5.5, 2.5) up to (6,3), i.e. (6,5) from the top left.
    const auto corner = glm::vec2(world.dest.pos);
    CHECK(worldToWindow(world, camera, {0, 0, 0}) == corner - glm::vec2(2, 1));
    CHECK(windowToFramebuffer(world, camera, corner + glm::vec2(2.5f, 2.5f)) == glm::ivec2(2, 1));
    CHECK_FALSE(windowToFramebuffer(world, camera, {0, 0}));
    CHECK_FALSE(windowToWorld(world, camera, corner, std::numeric_limits<float>::infinity()));
    auto hidden =
        worldLayout(computeOutputLayout({640, 360}, {0, 0}, ScaleMode::Fit), {640, 360}, 240);
    CHECK_FALSE(windowToFramebuffer(hidden, camera, {0, 0}));
    CHECK_FALSE(windowToWorld(hidden, camera, {0, 0}, 10));
    auto expanded = worldLayout(
        computeOutputLayout({640, 360}, {800, 400}, ScaleMode::IntegerExpand), {640, 360}, 240);
    CHECK(expanded.targetSize == glm::ivec2(300, 150));
    CHECK(worldLayout(viewport, {1, 1}, 4096).targetSize == glm::ivec2(kMaxTargetSize));
}

TEST_CASE("native density changes raster precision without scaling world coordinates") {
    using namespace obskur::render;
    for (int density : {1, 2, 3, 4}) {
        for (auto mode : kAllModes) {
            const auto view = computeOutputLayout({640, 360}, {1280, 720}, mode);
            const auto world = worldLayout(view, {640, 360}, 240, density);
            CHECK(world.targetSize == glm::ivec2(240, 135) * density);
            const auto camera = snapCamera({-120 * float(density), 80 * float(density)},
                                           world.targetSize, obskur::CameraMode::Pixel);
            auto pixel = worldToWindow(world, camera, {160, 160, 20});
            CHECK(pixel.x == doctest::Approx(640));
            CHECK(pixel.y == doctest::Approx(320));
            auto position = windowToWorld(world, camera, pixel, 20);
            REQUIRE(position);
            CHECK(position->x == doctest::Approx(160));
            CHECK(position->y == doctest::Approx(160));
            auto pick = windowToFramebuffer(world, camera, pixel + 0.5f);
            REQUIRE(pick);
            CHECK(*pick == glm::ivec2(120, 60) * density);
        }
    }
}

TEST_CASE("quality presets change only the requested lighting features") {
    using namespace obskur::render;
    CHECK(parseQuality("full") == Quality{});
    CHECK(parseQuality("soft") == Quality{.softShadows = true});
    CHECK(parseQuality("balanced") == Quality{.shadows = Shadows::Local});
    CHECK(parseQuality("low") == Quality{.shadows = Shadows::Blobs, .bloom = false, .fog = false});
    CHECK_FALSE(parseQuality(""));
    CHECK_FALSE(parseQuality("ultra"));
}

TEST_CASE("quality timing summary uses median and nearest rank P95 and rejects gaps") {
    using obskur::render::summarizeTimings;
    CHECK_FALSE(summarizeTimings({}));
    CHECK_FALSE(summarizeTimings({0, -1, 3}));
    CHECK_FALSE(summarizeTimings({std::numeric_limits<double>::quiet_NaN()}));
    CHECK_FALSE(summarizeTimings({std::numeric_limits<double>::infinity()}));
    const auto odd = summarizeTimings({3, 0, 1});
    REQUIRE(odd);
    CHECK(odd->medianMs == 1);
    CHECK(odd->p95Ms == 3);
    std::vector<double> samples;
    for (int i = 20; i > 0; --i) samples.push_back(i);
    const auto even = summarizeTimings(samples);
    REQUIRE(even);
    CHECK(even->medianMs == 10.5);
    CHECK(even->p95Ms == 19);
}

TEST_CASE("UI grids cover the visible world without changing its projection") {
    using namespace obskur::render;
    for (auto mode : kAllModes) {
        for (auto window : {glm::ivec2{1920, 1080},
                            {2560, 1440},
                            {683, 501},
                            {407, 760},
                            {129, 81},
                            {0, 0},
                            {10000, 5000}}) {
            const auto view = computeOutputLayout(kBase, window, mode);
            const auto world = worldLayout(view, kBase, 320, 2);
            const auto automatic = uiViewport(view, window, 0, 0);
            CHECK(automatic.layout == view);
            for (int request : {1, 2, 3, 5, 8, 999}) {
                CAPTURE(window.x);
                CAPTURE(window.y);
                CAPTURE(request);
                const auto ui = uiViewport(view, window, request, 6);
                CHECK(world == worldLayout(view, kBase, 320, 2));
                if (!window.x) {
                    CHECK(ui.safe.size == glm::ivec2{});
                    continue;
                }
                CHECK(ui.layout.exact());
                CHECK(ui.layout.targetSize.x <= kMaxTargetSize);
                CHECK(ui.layout.targetSize.y <= kMaxTargetSize);
                const auto low = glm::max(view.dest.pos, glm::ivec2{});
                const auto high = glm::min(view.dest.pos + view.dest.size, window);
                const auto& d = ui.layout.dest;
                CHECK(d.pos.x <= low.x);
                CHECK(d.pos.y <= low.y);
                CHECK(d.pos.x + d.size.x >= high.x);
                CHECK(d.pos.y + d.size.y >= high.y);
                const auto first = d.pos + ui.safe.pos * ui.layout.integerScale;
                const auto last = first + ui.safe.size * ui.layout.integerScale - 1;
                CHECK(first.x >= low.x);
                CHECK(first.y >= low.y);
                CHECK(last.x < high.x);
                CHECK(last.y < high.y);
                CHECK(targetPixel(ui.layout, first) == ui.safe.pos);
                CHECK(targetPixel(ui.layout, last) == ui.safe.pos + ui.safe.size - 1);
            }
        }
    }
}

TEST_CASE("UI safe edges exclude cropped cells and adapt a large preference to a small window") {
    using namespace obskur::render;
    const auto cropped = computeOutputLayout(kBase, {403, 205}, ScaleMode::IntegerLetterbox);
    auto ui = uiViewport(cropped, {403, 205}, 0, 4);
    CHECK(ui.safe.pos == -cropped.dest.pos + 4);
    CHECK(ui.safe.size == glm::ivec2{395, 197});
    ui = uiViewport(cropped, {403, 205}, 8, 0);
    CHECK(ui.layout.integerScale == 1);
    CHECK(ui.safe == WindowRect{{0, 0}, {403, 205}});
    const auto large = computeOutputLayout(kBase, {1920, 1080}, ScaleMode::IntegerExpand);
    ui = uiViewport(large, {1920, 1080}, 6, 32);
    CHECK(ui.layout.integerScale == 6);
    CHECK(ui.safe == WindowRect{{32, 22}, {256, 136}});
    const auto hd = uiViewport(large, {1920, 1080}, 1, 0);
    CHECK(hd.layout.targetSize == glm::ivec2{1920, 1080});
    CHECK(hd.layout.scale == glm::vec2{1, 1});
}
