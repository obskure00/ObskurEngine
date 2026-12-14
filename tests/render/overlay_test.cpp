// The F1 debug overlay (roadmap M0.6, ARCHITECTURE.md §17). In dev builds (OBSKUR_EDITOR) it must
// draw over the game frame when shown and leave no trace when hidden; in other builds it must not
// exist. Its contents (FPS, frame times) depend on real time, so these tests compare regions
// rather than a golden image.

#include "render_fixture.hpp"

#include "sim/physics/body.hpp"
#include "sim/scene/scene.hpp"

#include <SDL3/SDL.h>
#include <doctest/doctest.h>

namespace {

using obskur::test::kFrameHeight;
using obskur::test::kFrameWidth;
using obskur::test::makeRenderEngine;

constexpr glm::vec4 kDuskViolet{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

SDL_Event f1Down(bool repeat = false) {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = SDLK_F1;
    event.key.down = true;
    event.key.repeat = repeat;
    return event;
}

#if OBSKUR_EDITOR
SDL_Event f1Up() {
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_UP;
    event.key.key = SDLK_F1;
    return event;
}

// Pixels in [x0, x1) × [y0, y1) that differ between two frames of the same size.
int countDiffering(const obskur::assets::Image& a, const obskur::assets::Image& b, int x0, int y0,
                   int x1, int y1) {
    int n = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) n += a.at(x, y) != b.at(x, y) ? 1 : 0;
    }
    return n;
}
#endif

} // namespace

TEST_CASE("the engine records frame time and fixed steps per frame") {
    auto engine = makeRenderEngine(kDuskViolet);
    REQUIRE(engine->step(3));
    REQUIRE(engine->step(5));
    const obskur::FrameStats& stats = engine->frameStats();
    REQUIRE(stats.size() == 2);
    CHECK(stats.steps(0) == 3);
    CHECK(stats.lastSteps() == 5);
    CHECK(stats.lastFrameSeconds() >= 0.0);
}

#if OBSKUR_EDITOR

TEST_CASE("F1 shows the debug overlay over the frame and hides it without a trace") {
    auto engine = makeRenderEngine(kDuskViolet);
    REQUIRE_FALSE(engine->overlayVisible());

    REQUIRE(engine->step(1));
    const obskur::assets::Image hidden = engine->lastFrame();

    // F1 belongs to the editor: the event is consumed and toggles the overlay. Key repeat and the
    // key release do not toggle again.
    CHECK(engine->handleEvent(f1Down()));
    CHECK(engine->overlayVisible());
    CHECK(engine->handleEvent(f1Down(/*repeat=*/true)));
    CHECK(engine->handleEvent(f1Up()));
    REQUIRE(engine->overlayVisible());

    // ImGui sizes an auto-resizing window during its first frame and shows it from the second,
    // so render a few frames.
    for (int i = 0; i < 3; ++i) REQUIRE(engine->step(1));
    CHECK(engine->overlayFrameCount() == 3);
    const obskur::assets::Image shown = engine->lastFrame();

    // The stats window is pinned to the top-left corner, 10 px in.
    const int overlayPixels =
        countDiffering(hidden, shown, 0, 0, kFrameWidth / 2, kFrameHeight / 2);
    MESSAGE("overlay changed " << overlayPixels << " pixels in the top-left quarter");
    CHECK(overlayPixels > (kFrameWidth / 2) * (kFrameHeight / 2) / 4);
    // The 10 px margin above and left of the window stays untouched.
    CHECK(countDiffering(hidden, shown, 0, 0, kFrameWidth, 8) == 0);
    CHECK(countDiffering(hidden, shown, 0, 0, 8, kFrameHeight) == 0);
    // So does the far right, beyond the window's 240 px graphs.
    CHECK(countDiffering(hidden, shown, kFrameWidth - 20, 0, kFrameWidth, kFrameHeight) == 0);

    // Hidden again, the frame is exactly the overlay-free frame: ImGui restored all GL state.
    CHECK(engine->handleEvent(f1Down()));
    CHECK_FALSE(engine->overlayVisible());
    REQUIRE(engine->step(1));
    CHECK(engine->overlayFrameCount() == 3);
    CHECK_MESSAGE(engine->lastFrame() == hidden, "the frame after hiding the overlay changed");
}

TEST_CASE("the physics debug draw outlines the scene's shapes over the frame") {
    auto engine = makeRenderEngine(kDuskViolet);
    obskur::world::TileMap map({.size = {8, 8}});
    map.fillLevel({4, 0}, {4, 8}, 1);
    engine->scene().setMap(map);
    const auto hero = engine->scene().spawn({32.0f, 32.0f, 0.0f});
    engine->scene().registry().emplace<obskur::physics::Body>(hero);
    obskur::test::setCameraTopLeft(*engine, {-160.0f, -40.0f});
    engine->setOverlayVisible(true);
    REQUIRE(engine->step(2));
    CHECK(engine->physicsDebugLines() == 0); // off by default
    const obskur::assets::Image plain = engine->lastFrame();
    engine->setPhysicsDebugDraw(true);
    REQUIRE(engine->step(1));
    CHECK(engine->physicsDebugLines() > 0);
    // The lines draw over the map, right of the stats window.
    CHECK(countDiffering(plain, engine->lastFrame(), kFrameWidth - 60, 0, kFrameWidth,
                         kFrameHeight) > 0);
}

TEST_CASE("EngineOptions::showOverlay starts with the overlay shown") {
    if (!SDL_WasInit(SDL_INIT_VIDEO)) REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    const obskur::AppDesc desc{
        .title = "obskur_render_tests",
        .window = {.width = kFrameWidth, .height = kFrameHeight},
        .clearColor = kDuskViolet,
    };
    auto engine = obskur::Engine::create(desc, {.hidden = true, .showOverlay = true});
    REQUIRE(engine != nullptr);
    CHECK(engine->overlayVisible());
    REQUIRE(engine->step(1));
    CHECK(engine->overlayFrameCount() == 1);
}

#else

TEST_CASE("builds without OBSKUR_EDITOR have no debug overlay") {
    auto engine = makeRenderEngine(kDuskViolet);
    CHECK_FALSE(engine->handleEvent(f1Down())); // F1 is left to the game
    engine->setOverlayVisible(true);
    CHECK_FALSE(engine->overlayVisible());
    REQUIRE(engine->step(1));
    CHECK(engine->overlayFrameCount() == 0);
}

#endif
