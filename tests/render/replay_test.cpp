// Replays through Engine::step (ARCHITECTURE.md §18.2 "Replays"; roadmap M3.9): a session
// recorded from the input devices plays back in a fresh engine to the same frame hashes, step by
// step, and the devices take over again when the recording ends.

#include "render_fixture.hpp"

#include "render/atlas.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/state_hash.hpp"

#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

namespace {

using obskur::Engine;
using obskur::test::makeRenderEngine;

constexpr glm::vec4 kDuskViolet{28.0f / 255, 23.0f / 255, 41.0f / 255, 1.0f};
constexpr std::uint16_t kSpace = 44;
constexpr std::uint16_t kD = 7;
constexpr std::uint16_t kW = 26;

// A hero sprite with player control on a flat map, followed by the camera, and world-fixed
// rectangles that scroll as it moves.
void build(Engine& engine) {
    obskur::scene::Scene& scene = engine.scene();
    scene.setMap(obskur::world::TileMap({.size = {16, 16}}));
    obskur::assets::Image hero(8, 16, {230, 200, 60, 255});
    for (int x = 0; x < 8; ++x) hero.set(x, 0, {255, 255, 255, 255});
    const auto region = engine.atlas().add(hero);
    REQUIRE(region.has_value());
    engine.spriteImages().push_back(*region);
    const auto e = scene.spawn({128.0f, 128.0f, 0.0f});
    scene.registry().emplace<obskur::physics::Body>(e);
    scene.registry().emplace<obskur::scene::PlayerControl>(e);
    scene.registry().emplace<obskur::scene::Sprite>(e, obskur::scene::Sprite{.pivot = {4, 15}});
    scene.systems().add(obskur::scene::Phase::Gameplay, "player control",
                        obskur::scene::playerControl);
    scene.follow(e);
    for (int i = 0; i < 12; ++i) {
        engine.debugRects().push_back({.pos = {-200 + 37 * i, 20 + 13 * (i % 5)},
                                       .size = {9, 5},
                                       .color = {0.3f, 0.6f, 0.9f, 1}});
    }
}

void play(obskur::input::Devices& d, int i) {
    if (i == 2) d.keyDown(kD);
    if (i == 20) d.keyDown(kSpace);
    if (i == 21) d.keyUp(kSpace);
    if (i == 40) d.keyDown(kW);
    if (i == 60) d.keyUp(kD);
    if (i == 75) d.keyUp(kW);
}

} // namespace

TEST_CASE("a recorded session replays through Engine::step to the same frame hashes") {
    constexpr int kSteps = 90;
    std::vector<std::uint64_t> frames, states;
    obskur::input::InputRecording recording;
    {
        auto engine = makeRenderEngine(kDuskViolet);
        build(*engine);
        engine->startRecording();
        for (int i = 0; i < kSteps; ++i) {
            play(engine->inputDevices(), i);
            REQUIRE(engine->step(1));
            frames.push_back(engine->lastTargetHash());
            states.push_back(obskur::scene::stateHash(engine->scene()));
        }
        recording = engine->stopRecording();
        CHECK_FALSE(engine->recording());
    }
    REQUIRE(recording.size() == kSteps);
    // The frames moved: the session is not trivially constant.
    CHECK(frames.front() != frames[40]);
    CHECK(frames[40] != frames[80]);

    auto engine = makeRenderEngine(kDuskViolet);
    build(*engine);
    engine->playRecording(recording);
    CHECK(engine->replaying());
    // Devices pressed during a replay are ignored.
    engine->inputDevices().keyDown(kW);
    for (int i = 0; i < kSteps; ++i) {
        REQUIRE(engine->step(1));
        REQUIRE_MESSAGE(engine->lastTargetHash() == frames[static_cast<std::size_t>(i)],
                        "frame " << i << " differs");
        REQUIRE(obskur::scene::stateHash(engine->scene()) == states[static_cast<std::size_t>(i)]);
    }
    CHECK(engine->replayPosition() == kSteps);
    // Played out: the held W key walks the hero again.
    const std::uint64_t before = obskur::scene::stateHash(engine->scene());
    REQUIRE(engine->step(2));
    CHECK_FALSE(engine->replaying());
    CHECK(obskur::scene::stateHash(engine->scene()) != before);
}
