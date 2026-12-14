// The camera (roadmap M1.5, ARCHITECTURE.md §4.7): debug rectangles and sprites live in world
// pixels; the pixel camera snaps to whole pixels, and the smooth camera renders a (W+2)×(H+2)
// framebuffer at floor(cam) that the upscale pass shifts by frac(cam). Goldens cover both modes
// at fractional camera positions, and CPU references check every pixel exactly.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "gfx/debug.hpp"
#include "render/atlas.hpp"
#include "render/camera.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <ostream> // doctest prints the captured std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace {

namespace gfx = obskur::gfx;
using obskur::CameraMode;
using obskur::DebugRect;
using obskur::DebugSprite;
using obskur::Engine;
using obskur::ScaleMode;
using obskur::assets::Image;
using obskur::render::CameraView;
using obskur::test::kFrameHeight;
using obskur::test::kFrameWidth;
using obskur::test::makeRenderEngine;
using obskur::test::RenderEngineDesc;

constexpr glm::vec4 kDuskViolet{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr glm::u8vec4 kDuskViolet8{28, 23, 41, 255};
constexpr glm::vec4 kAmber{230.0f / 255, 168.0f / 255, 46.0f / 255, 1.0f};
constexpr glm::u8vec4 kAmber8{230, 168, 46, 255};

Image makeImage(int w, int h, int seed) {
    Image image(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const auto r = static_cast<std::uint8_t>((seed * 53 + x * 17 + y * 3) & 0xFF);
            const auto g = static_cast<std::uint8_t>((seed * 29 + y * 23 + x * 5) & 0xFF);
            const auto b = static_cast<std::uint8_t>((seed * 71 + (x ^ y) * 11) & 0xFF);
            image.set(x, y, {r, g, b, 255});
        }
    }
    for (int y = 0; y < h / 3; ++y) {
        for (int x = w - 1 - y; x < w; ++x) image.set(x, y, {0, 0, 0, 0});
    }
    return image;
}

// A world of a rectangle and a grid of sprites around the origin, some at negative positions.
// Returns the images by sprite.
std::vector<Image> buildWorld(Engine& engine) {
    engine.debugRects().push_back(
        {.pos = {-20, -30}, .size = {90, 60}, .color = kAmber}); // straddles the world origin
    std::vector<Image> images;
    for (int i = 0; i < 12; ++i) images.push_back(makeImage(9 + i * 3 % 17, 8 + i * 5 % 13, i + 1));
    const auto regions = engine.atlas().add(images);
    std::vector<Image> bySprite;
    for (int i = 0; i < 48; ++i) {
        const auto k = static_cast<std::size_t>(i % 12);
        REQUIRE(regions[k].has_value());
        const glm::ivec2 pos{-60 + (i % 8) * 47, -50 + (i / 8) * 41};
        engine.debugSprites().push_back({.pos = pos, .region = *regions[k]});
        bySprite.push_back(images[k]);
    }
    return bySprite;
}

// The CPU reference of the framebuffer: the world drawn at view.origin.
Image renderWorld(Engine& engine, const std::vector<Image>& images, const CameraView& view) {
    Image fb(view.framebufferSize.x, view.framebufferSize.y, kDuskViolet8);
    const auto put = [&](glm::ivec2 world, glm::u8vec4 c) {
        const glm::ivec2 p = view.worldToFramebuffer(world);
        if (p.x >= 0 && p.y >= 0 && p.x < fb.width && p.y < fb.height) fb.set(p.x, p.y, c);
    };
    for (const DebugRect& r : engine.debugRects()) {
        for (int y = 0; y < r.size.y; ++y) {
            for (int x = 0; x < r.size.x; ++x) put(r.pos + glm::ivec2(x, y), kAmber8);
        }
    }
    const auto& sprites = engine.debugSprites();
    for (std::size_t i = 0; i < sprites.size(); ++i) {
        const Image& image = images[i];
        for (int y = 0; y < image.height; ++y) {
            for (int x = 0; x < image.width; ++x) {
                const glm::u8vec4 t = image.at(x, y);
                if (obskur::assets::isOpaque(t)) put(sprites[i].pos + glm::ivec2(x, y), t);
            }
        }
    }
    return fb;
}

// The CPU reference of the integer upscale with the camera shift (render/camera.hpp): window
// pixel q (from the destination's bottom-left, y up) shows texel (q + shift) / scale.
Image upscaleReference(const Image& fb, const CameraView& view, int scale, glm::ivec2 window) {
    const glm::ivec2 shift = obskur::render::upscaleShiftInteger(view, scale);
    Image out(window.x, window.y, {0, 0, 0, 255});
    for (int y = 0; y < window.y; ++y) {
        for (int x = 0; x < window.x; ++x) {
            const int qUp = window.y - 1 - y;
            const int tx = (x + shift.x) / scale;
            const int tUp = (qUp + shift.y) / scale;
            out.set(x, y, fb.at(tx, fb.height - 1 - tUp));
        }
    }
    return out;
}

void requireMatch(const Image& actual, const Image& expected, int tolerance) {
    const auto diff = obskur::test::compareImages(actual, expected, tolerance);
    CHECK_MESSAGE(diff.matches(), obskur::test::describe(diff, actual, expected, tolerance));
}

void requireGolden(const char* name, const Image& image) {
    const auto result =
        obskur::test::checkGolden(name, image, 0, obskur::test::defaultGoldenConfig());
    if (result.passed && !result.message.empty()) MESSAGE(result.message); // update mode
    CHECK_MESSAGE(result.passed, result.message);
}

// A 320×180 view in a window twice its size, letterboxed: an exact 2× upscale.
RenderEngineDesc doubledView() {
    return {.clearColor = kDuskViolet,
            .window = {2 * kFrameWidth, 2 * kFrameHeight},
            .resolution = {kFrameWidth, kFrameHeight},
            .scaleMode = ScaleMode::IntegerLetterbox};
}

} // namespace

TEST_CASE("golden: the pixel camera snaps a fractional position to whole pixels") {
    auto engine = makeRenderEngine(kDuskViolet);
    const auto images = buildWorld(*engine);
    engine->camera().mode = CameraMode::Pixel;
    obskur::test::setCameraTopLeft(*engine, {-37.4f, -12.6f});

    gfx::resetDebugCounters();
    REQUIRE(engine->step(1));
    const CameraView& view = engine->cameraView();
    CHECK(view.origin == glm::ivec2(-37, -13));
    CHECK(view.framebufferSize == glm::ivec2(kFrameWidth, kFrameHeight));
    requireMatch(engine->lastTarget(), renderWorld(*engine, images, view), 0);
    CHECK(gfx::debugCounters().errors == 0);
    requireGolden("camera_pixel", engine->lastTarget());

    // Anywhere within half a pixel of the same whole position gives the same frame.
    const Image first = engine->lastTarget();
    obskur::test::setCameraTopLeft(*engine, {-36.51f, -13.49f});
    REQUIRE(engine->step(1));
    CHECK(engine->lastTarget() == first);
}

TEST_CASE("golden: the smooth camera shifts the margin framebuffer by frac(cam)") {
    auto engine = makeRenderEngine(doubledView());
    const auto images = buildWorld(*engine);
    engine->camera().mode = CameraMode::Smooth;
    obskur::test::setCameraTopLeft(*engine, {-37.5f, -12.25f});

    gfx::resetDebugCounters();
    REQUIRE(engine->step(1));
    const CameraView& view = engine->cameraView();
    CHECK(view.origin == glm::ivec2(-39, -14)); // floor(cam) − 1
    CHECK(view.framebufferSize == glm::ivec2(kFrameWidth + 2, kFrameHeight + 2));
    REQUIRE(engine->outputLayout().integerScale == 2);
    REQUIRE(engine->outputLayout().exact());

    // The framebuffer holds the world at floor(cam) − 1, margin included ...
    const Image fb = renderWorld(*engine, images, view);
    requireMatch(engine->lastTarget(), fb, 0);
    // ... and the window shows it shifted by frac(cam): (0.5, 0.25) texels, 1 and 0.5 → 1 window
    // pixels at 2×, every texel still a whole 2×2 block.
    const glm::ivec2 window = engine->framebufferSize();
    requireMatch(engine->lastFrame(), upscaleReference(fb, view, 2, window), 0);
    CHECK(gfx::debugCounters().errors == 0);
    requireGolden("camera_smooth", engine->lastFrame());
}

TEST_CASE("smooth and pixel cameras show the same window at whole positions") {
    const auto frame = [](CameraMode mode, glm::vec2 cam) {
        auto engine = makeRenderEngine(doubledView());
        buildWorld(*engine);
        engine->camera().mode = mode;
        obskur::test::setCameraTopLeft(*engine, cam);
        REQUIRE(engine->step(1));
        return engine->lastFrame();
    };
    CHECK(frame(CameraMode::Pixel, {-21.0f, 8.0f}) == frame(CameraMode::Smooth, {-21.0f, 8.0f}));
    CHECK(frame(CameraMode::Pixel, {0.0f, 0.0f}) == frame(CameraMode::Smooth, {0.0f, 0.0f}));
}

TEST_CASE("the smooth camera scrolls one window pixel at a time at 4x") {
    // A 160×90 view in a 640×360 window: 4×. Moving the camera by a quarter texel moves the
    // picture by exactly one window pixel; the pixel camera would jump four at once.
    auto engine = makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet,
                                                    .window = {640, 360},
                                                    .resolution = {160, 90},
                                                    .scaleMode = ScaleMode::IntegerLetterbox});
    buildWorld(*engine);
    engine->camera().mode = CameraMode::Smooth;
    obskur::test::setCameraTopLeft(*engine, {10.0f, 5.0f});
    REQUIRE(engine->step(1));
    const Image base = engine->lastFrame();
    REQUIRE(engine->outputLayout().integerScale == 4);
    for (int i = 1; i < 4; ++i) {
        obskur::test::setCameraTopLeft(*engine, {10.0f + 0.25f * static_cast<float>(i), 5.0f});
        REQUIRE(engine->step(1));
        const Image& moved = engine->lastFrame();
        int mismatches = 0;
        for (int y = 0; y < base.height; ++y) {
            for (int x = 0; x + i < base.width; ++x) {
                if (moved.at(x, y) != base.at(x + i, y)) ++mismatches;
            }
        }
        CHECK_MESSAGE(mismatches == 0, "shift " << i << ": " << mismatches << " pixels differ");
    }
}

TEST_CASE("the smooth camera works with fit and integer-expand") {
    for (const ScaleMode mode : {ScaleMode::Fit, ScaleMode::IntegerExpand}) {
        auto engine = makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet,
                                                        .window = {500, 300},
                                                        .resolution = {kFrameWidth, kFrameHeight},
                                                        .scaleMode = mode});
        const auto images = buildWorld(*engine);
        engine->camera().mode = CameraMode::Smooth;
        obskur::test::setCameraTopLeft(*engine, {3.3f, -7.8f});
        gfx::resetDebugCounters();
        REQUIRE(engine->step(1));
        const CameraView& view = engine->cameraView();
        CHECK(view.framebufferSize == engine->outputLayout().targetSize + 2);
        requireMatch(engine->lastTarget(), renderWorld(*engine, images, view), 0);
        CHECK(gfx::debugCounters().errors == 0);
    }
}

TEST_CASE("the camera's position is the view's centre, whatever size integer-expand gives it") {
    for (const glm::ivec2 window : {glm::ivec2{640, 360}, glm::ivec2{702, 401}}) {
        auto engine = makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet,
                                                        .window = window,
                                                        .resolution = {kFrameWidth, kFrameHeight},
                                                        .scaleMode = ScaleMode::IntegerExpand});
        engine->debugRects().push_back({.pos = {40, -30}, .size = {1, 1}, .color = {1, 1, 1, 1}});
        engine->camera() = {.position = {40.0f, -30.0f}, .mode = CameraMode::Pixel};
        REQUIRE(engine->step(1));
        const glm::ivec2 target = engine->outputLayout().targetSize;
        CHECK(engine->cameraView().origin == glm::ivec2{40, -30} - target / 2);
        // The world pixel at the camera position is drawn at the target's centre pixel.
        CHECK(engine->lastTarget().at(target.x / 2, target.y / 2) ==
              glm::u8vec4{255, 255, 255, 255});
    }
}

TEST_CASE("the engine renders from the scene's camera rig while it follows an entity") {
    auto engine = makeRenderEngine(kDuskViolet);
    obskur::scene::Scene& scene = engine->scene();
    const auto hero = scene.spawn({100.0f, 20.0f, 8.0f});
    scene.follow(hero, {.deadzone = {0.0f, 0.0f}, .lookahead = 0.0f, .offset = {0.0f, 0.0f}});
    REQUIRE(engine->step(1));
    CHECK(engine->camera().position == obskur::project({100.0f, 20.0f, 8.0f}));
    scene.teleport(hero, {0.0f, 0.0f, 0.0f});
    REQUIRE(engine->step(1));
    CHECK(engine->camera().position == glm::vec2{0.0f, 0.0f});
    CHECK(engine->cameraView().origin == -engine->outputLayout().targetSize / 2);
    // Without a target, the engine's camera is the game's again.
    scene.camera().stopFollowing();
    engine->camera().position = {5.0f, 5.0f};
    REQUIRE(engine->step(1));
    CHECK(engine->camera().position == glm::vec2{5.0f, 5.0f});
}
