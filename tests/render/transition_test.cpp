// The scene stack's overlays and transitions (roadmap M9.6, ARCHITECTURE.md §7.5): a pause
// screen freezes the world but not the UI, and fade, dither and dither-dissolve transitions are
// goldens at fixed steps.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "ui/screen.hpp"

#include <SDL3/SDL.h>
#include <doctest/doctest.h>

#include <ostream> // doctest prints the captured std::string through operator<< (MSVC needs it)
#include <string>
#include <tuple>

namespace {

using obskur::Engine;
using obskur::ScaleMode;
using obskur::assets::Image;
using obskur::test::makeRenderEngine;
using obskur::test::RenderEngineDesc;
namespace ui = obskur::ui;

constexpr glm::vec4 kDuskViolet{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};

void requireGolden(const char* name, const Image& image) {
    const auto result =
        obskur::test::checkGolden(name, image, 0, obskur::test::defaultGoldenConfig());
    if (result.passed && !result.message.empty()) MESSAGE(result.message); // update mode
    CHECK_MESSAGE(result.passed, result.message);
}

std::unique_ptr<Engine> makeEngine() {
    auto engine = makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet,
                                                    .window = {240, 135},
                                                    .resolution = {240, 135},
                                                    .scaleMode = ScaleMode::IntegerLetterbox});
    REQUIRE(engine->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));
    return engine;
}

// Scene A: green stripes; scene B: amber blocks. Debug rectangles stand in for a level.
void sceneA(Engine& engine) {
    auto& r = engine.debugRects();
    r.clear();
    for (int x = 0; x < 240; x += 24) {
        r.push_back({.pos = {x, 0}, .size = {12, 135}, .color = {0.35f, 0.55f, 0.4f, 1.0f}});
    }
}
void sceneB(Engine& engine) {
    auto& r = engine.debugRects();
    r.clear();
    for (int y = 10; y < 135; y += 40) {
        for (int x = 10; x < 240; x += 50) {
            r.push_back({.pos = {x, y}, .size = {30, 25}, .color = {0.85f, 0.62f, 0.25f, 1.0f}});
        }
    }
}

void tap(Engine& engine, SDL_Scancode key) {
    engine.inputDevices().keyDown(static_cast<std::uint16_t>(key));
    REQUIRE(engine.step(1));
    engine.inputDevices().keyUp(static_cast<std::uint16_t>(key));
    REQUIRE(engine.step(1));
}

} // namespace

TEST_CASE("a pause screen freezes the world but not the UI") {
    auto engine = makeEngine();
    sceneA(*engine);
    auto& scene = engine->scene();
    const auto mover = scene.spawn({0.0f, 0.0f, 0.0f});
    scene.tweens().field(mover, "Transform", "x", {100, 0, 0, 0},
                         {.seconds = 2.0f, .ease = obskur::scene::Ease::Linear});
    REQUIRE(engine->step(30));
    const float x0 = scene.registry().get<obskur::scene::Transform>(mover).x;
    CHECK(x0 == doctest::Approx(25.0f));

    ui::Screen& pause = engine->uiStack().push("pause");
    pause.pausesWorld = true;
    pause.root().background = "panel";
    pause.root().stretch = true;
    pause.root().add<ui::Label>("title", "Paused").colour = "title";
    pause.root().add<ui::Button>("resume", "Resume");
    pause.root().add<ui::Button>("quit", "Quit");
    float glow = 0.0f;
    engine->uiTweens().value(&glow, 1.0f, {.seconds = 0.5f});

    const std::uint64_t steps = scene.stepCount();
    REQUIRE(engine->step(1));
    CHECK(engine->worldPaused());
    REQUIRE(pause.focus() != nullptr);
    CHECK(pause.focus()->id() == "resume");
    const Image world = engine->lastTarget();
    tap(*engine, SDL_SCANCODE_DOWN); // the menu takes the input; the world does not move
    CHECK(pause.focus()->id() == "quit");
    REQUIRE(engine->step(30));
    CHECK(scene.stepCount() == steps);
    CHECK(scene.registry().get<obskur::scene::Transform>(mover).x == x0);
    CHECK(engine->lastTarget() == world); // not even the clock moves
    CHECK(glow == doctest::Approx(1.0f)); // UI tweens run on
    requireGolden("pause_overlay", engine->lastFrame());

    tap(*engine, SDL_SCANCODE_ESCAPE); // cancel closes the pause screen
    CHECK(engine->uiStack().empty());
    CHECK_FALSE(engine->worldPaused());
    REQUIRE(engine->step(30));
    CHECK(scene.stepCount() > steps);
    CHECK(scene.registry().get<obskur::scene::Transform>(mover).x > x0);
}

TEST_CASE("a modal dims the full game, leaving letterbox bars clear of partial UI cells") {
    auto engine = makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet,
                                                    .window = {1660, 960},
                                                    .resolution = {320, 180},
                                                    .scaleMode = ScaleMode::IntegerLetterbox});
    REQUIRE(engine->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));
    auto s = engine->settings();
    s.uiScale = 3; // 1600 wide game, 534 UI columns, one device pixel overhang per side
    s.uiSafeInset = 20;
    engine->setSettings(s);
    REQUIRE(engine->step(1));
    const auto before = engine->lastFrame();
    engine->uiStack().push("base");
    engine->uiStack().push("modal").modal = true;
    REQUIRE(engine->step(1));
    REQUIRE(engine->uiLayout().dest.pos.x == 29);
    CHECK(engine->lastUi().at(0, 0).a > 0);
    CHECK(engine->lastFrame().at(30, 30) != before.at(30, 30));
    engine->ui().rect({.size = engine->uiLayout().targetSize}, ui::kWhite);
    REQUIRE(engine->step(1));
    CHECK(engine->lastFrame().at(29, 30) == before.at(29, 30));
    CHECK(engine->lastFrame().at(1630, 30) == before.at(1630, 30));
    CHECK(engine->lastFrame().at(30, 30) != before.at(30, 30));
}

TEST_CASE("a dissolve keeps the entire previous scene when the UI resolution changes") {
    auto engine = makeRenderEngine(RenderEngineDesc{.clearColor = kDuskViolet,
                                                    .window = {720, 405},
                                                    .resolution = {240, 135},
                                                    .scaleMode = ScaleMode::IntegerLetterbox});
    sceneA(*engine);
    REQUIRE(engine->step(1));
    const auto frame = engine->lastFrame();
    REQUIRE(frame.at(0, 0) != frame.at(40, 0));
    engine->transition({.kind = Engine::TransitionKind::Dissolve, .seconds = 1.f});
    sceneB(*engine);
    auto opts = engine->settings();
    opts.uiScale = 1;
    engine->setSettings(opts);
    REQUIRE(engine->step(0));
    CHECK(engine->lastUi().width == 720);
    CHECK(engine->lastFrame() == frame);
}

TEST_CASE("golden: fade, dither and dissolve transitions at fixed steps") {
    using Kind = Engine::TransitionKind;
    for (const auto& [kind, name, shotStep] :
         {std::tuple{Kind::Fade, "transition_fade", 9},
          std::tuple{Kind::Dither, "transition_dither", 9},
          std::tuple{Kind::Dissolve, "transition_dissolve", 12}}) {
        const std::string label = name;
        CAPTURE(label);
        auto engine = makeEngine();
        sceneA(*engine);
        REQUIRE(engine->step(1));
        int midpoints = 0;
        int midpointStep = -1;
        int step = 0;
        engine->transition({.kind = kind, .seconds = 0.6f, .colour = {0.05f, 0.04f, 0.08f, 1.0f}},
                           [&](Engine& e) {
                               ++midpoints;
                               midpointStep = step;
                               sceneB(e);
                           });
        CHECK(engine->transitioning());
        for (step = 1; step <= 40; ++step) {
            REQUIRE(engine->step(1));
            if (step == shotStep) requireGolden(name, engine->lastFrame());
            if (kind != Kind::Dissolve && step == 18) {
                CHECK(engine->transitionAmount() == 1.0f); // fully covered for the switch
            }
        }
        CHECK(midpoints == 1);
        // Fade and dither switch at the halfway step (18 of 36), dissolve right away.
        CHECK(midpointStep == (kind == Kind::Dissolve ? 1 : 19));
        CHECK_FALSE(engine->transitioning());
        // Afterwards the frame is scene B, untouched.
        auto plain = makeEngine();
        sceneB(*plain);
        REQUIRE(plain->step(1));
        CHECK(engine->lastFrame() == plain->lastFrame());
    }
}
