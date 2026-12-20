// Input recording and replay (ARCHITECTURE.md §18.2 "Replays"; roadmap M3.9): recordings keep
// the latched input of every step, survive JSON exactly, and replay a deterministic scene to the
// same state hashes.

#include "core/hash.hpp"
#include "sim/input/actions.hpp"
#include "sim/input/devices.hpp"
#include "sim/input/recording.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/state_hash.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

using namespace obskur;
using input::Input;
using input::InputFrame;
using input::InputRecording;

namespace {

constexpr std::uint16_t kSpace = 44;
constexpr std::uint16_t kD = 7;
constexpr std::uint16_t kW = 26;
constexpr std::uint16_t kLeftX = 0;
constexpr float kDt = 1.0f / 60.0f;

// A plateau north of y = 128 and a hero with player control south of it.
struct Game {
    scene::Scene scene;
    entt::entity hero;

    Game() {
        world::TileMap map({.size = {16, 16}});
        map.fillLevel({0, 0}, {16, 8}, 1);
        scene.setMap(map);
        hero = scene.spawn({128.0f, 200.0f, 0.0f});
        scene.registry().emplace<physics::Body>(hero);
        scene.registry().emplace<scene::PlayerControl>(hero);
        scene.systems().add(scene::Phase::Gameplay, "player control", scene::playerControl);
        scene.follow(hero);
    }
};

// What a player does on step i: walk up, jump at the cliff, walk right, tap jump on the way.
void play(input::Devices& d, int i) {
    if (i == 0) d.keyDown(kW);
    if (i == 50) d.keyDown(kSpace);
    if (i == 51) d.keyUp(kSpace);
    if (i == 90) {
        d.keyUp(kW);
        d.keyDown(kD);
    }
    if (i == 120) d.gamepadAxis(kLeftX, -0.75f); // the stick against the key: they add up
    if (i == 140) {
        d.keyDown(kSpace);
        d.keyUp(kSpace); // a tap between two steps
    }
}

} // namespace

TEST_CASE("capture and replay move an Input's step state, matched by name") {
    input::Devices d;
    Input live(input::defaultBindings());
    InputRecording rec(input::defaultBindings());
    d.keyDown(kSpace);
    d.keyDown(kD);
    live.latch(d);
    const InputFrame f = live.capture(rec.actionNames(), rec.axisNames());

    // Another Input whose bindings list the same actions in a different order, plus one more.
    input::Bindings other = input::defaultBindings();
    std::reverse(other.actions.begin(), other.actions.end());
    other.actions.push_back({.name = "extra", .sources = {}});
    Input replayed(other);
    replayed.replay(rec.actionNames(), rec.axisNames(), f);
    CHECK(replayed.pressed("jump"));
    CHECK(replayed.down("jump"));
    CHECK_FALSE(replayed.released("jump"));
    CHECK_FALSE(replayed.down("extra"));
    CHECK(replayed.axis("move") == glm::vec2{1.0f, 0.0f});
    CHECK(replayed.steps() == 1);
    CHECK(replayed.capture(rec.actionNames(), rec.axisNames()) == f);

    // A tap inside one step: pressed and released together.
    d.keyUp(kSpace);
    d.keyDown(kSpace);
    d.keyUp(kSpace);
    live.latch(d);
    live.latch(d);
    d.keyDown(kSpace);
    d.keyUp(kSpace);
    live.latch(d);
    const InputFrame tap = live.capture(rec.actionNames(), rec.axisNames());
    replayed.replay(rec.actionNames(), rec.axisNames(), tap);
    CHECK(replayed.pressed("jump"));
    CHECK(replayed.released("jump"));
    CHECK_FALSE(replayed.down("jump"));
}

TEST_CASE("recordings preserve world cursor only for pointing presses, including fast taps") {
    Input live(input::defaultBindings());
    InputRecording rec(live.bindings());
    input::Devices devices;
    const glm::vec2 point{13.25f, -7.5f};
    CHECK_FALSE(devices.hasMouse());
    devices.mouseMove({0, 0});
    CHECK(devices.hasMouse());
    devices.keyDown(21); // R
    devices.keyUp(21);
    devices.gamepadButton(3, true); // North
    live.latch(devices, point);
    REQUIRE(live.pressed("dodge"));
    CHECK_FALSE(live.cursorGround("dodge"));
    CHECK(live.cursorGround("tab_next") == point);
    rec.append(live.capture(rec.actionNames(), rec.axisNames()));
    live.latch(devices, point);
    CHECK_FALSE(live.cursorGround("tab_next"));
    auto restored = InputRecording::fromJson(rec.toJson(), nullptr);
    REQUIRE(restored);
    live.replay(restored->actionNames(), restored->axisNames(), restored->frame(0));
    CHECK(live.cursorGround("tab_next") == point);
    CHECK_FALSE(live.cursorGround("dodge"));
    live.reset();
    CHECK_FALSE(live.cursorGround("tab_next"));
    devices.mouseButton(1, true);
    live.latch(devices, point);
    CHECK(live.cursorGround("attack") == point);
    CHECK_FALSE(InputRecording::fromJson(
        R"({"format":"obskur-input","version":1,"actions":[],"axes":[],
            "frames":[{"a":[],"x":[],"m":[0,0],"ground":[1]}]})",
        nullptr));
    CHECK_FALSE(InputRecording::fromJson(
        R"({"format":"obskur-input","version":1,"actions":[],"axes":[],
            "frames":[{"a":[],"x":[],"m":[0,0],"ground":[1e90,3]}]})",
        nullptr));
}

TEST_CASE("recordings round-trip through JSON exactly, runs of equal frames stored once") {
    InputRecording rec(input::defaultBindings());
    const std::size_t actions = rec.actionNames().size();
    InputFrame rest{
        std::vector<std::uint8_t>(actions, 0), {{0.0f, 0.0f}}, {0.0f, 0.0f}, std::nullopt};
    InputFrame walk = rest;
    walk.axes[0] = {0.8944271802902222f, -0.1f / 3.0f};
    walk.mouse = {123.25f, -0.0f};
    walk.actions[1] = Input::kDown | Input::kPressed;
    for (int i = 0; i < 100; ++i) rec.append(rest);
    rec.append(walk);
    for (int i = 0; i < 20; ++i) rec.append(walk);
    rec.append(rest);

    const std::string json = rec.toJson();
    CHECK(json.find("\"n\":100") != std::string::npos);
    CHECK(json.find("\"n\":21") != std::string::npos);
    std::string error;
    const auto back = InputRecording::fromJson(json, &error);
    REQUIRE_MESSAGE(back, error);
    CHECK(*back == rec);
    CHECK(back->size() == 122);
    CHECK(std::signbit(back->frame(101).mouse.y)); // −0 survives

    const auto path = std::filesystem::temp_directory_path() / "obskur_recording_test.json";
    REQUIRE(rec.save(path));
    const auto loaded = InputRecording::load(path, &error);
    REQUIRE_MESSAGE(loaded, error);
    CHECK(*loaded == rec);
    std::filesystem::remove(path);

    CHECK_FALSE(InputRecording::fromJson("[]", &error));
    CHECK_FALSE(InputRecording::fromJson(R"({"format": "other", "version": 1})", &error));
    CHECK_FALSE(InputRecording::fromJson(
        R"({"format": "obskur-input", "version": 1, "actions": ["a"], "axes": [],
            "frames": [{"a": [1, 2], "x": [], "m": [0, 0]}]})",
        &error));
    CHECK(error.find("does not match") != std::string::npos);
    CHECK_FALSE(InputRecording::fromJson(
        R"({"format": "obskur-input", "version": 1, "actions": [], "axes": [], "steps": 3,
            "frames": [{"a": [], "x": [], "m": [0, 0], "n": 2}]})",
        &error));
    CHECK_FALSE(InputRecording::load("/no/such/recording.json", &error));
}

TEST_CASE("a recorded session replays to the same state hash at every step") {
    Game live;
    input::Devices devices;
    InputRecording rec(live.scene.input().bindings());
    std::vector<std::uint64_t> hashes;
    for (int i = 0; i < 240; ++i) {
        play(devices, i);
        live.scene.input().latch(devices);
        rec.append(live.scene.input().capture(rec.actionNames(), rec.axisNames()));
        live.scene.step(kDt);
        hashes.push_back(scene::stateHash(live.scene));
    }
    // The session did something: the hero climbed the cliff.
    CHECK(live.scene.registry().get<scene::Transform>(live.hero).z == 16.0f);

    const auto again = InputRecording::fromJson(rec.toJson(), nullptr);
    REQUIRE(again);
    Game replay;
    for (int i = 0; i < 240; ++i) {
        replay.scene.input().replay(again->actionNames(), again->axisNames(),
                                    again->frame(static_cast<std::size_t>(i)));
        replay.scene.step(kDt);
        REQUIRE_MESSAGE(scene::stateHash(replay.scene) == hashes[static_cast<std::size_t>(i)],
                        "the replay diverged at step " << i);
    }

    // Any different input diverges.
    Game other;
    for (int i = 0; i < 240; ++i) {
        InputFrame f = again->frame(static_cast<std::size_t>(i));
        if (i == 100) f.axes[0].y += 0.1f;
        other.scene.input().replay(again->actionNames(), again->axisNames(), f);
        other.scene.step(kDt);
    }
    CHECK(scene::stateHash(other.scene) != hashes.back());
}

TEST_CASE("FNV-1a matches its reference values") {
    CHECK(fnv1a64({}) == 0xcbf29ce484222325ULL);
    const std::uint8_t a[] = {'a'};
    CHECK(fnv1a64(a) == 0xaf63dc4c8601ec8cULL);
    const std::uint8_t foobar[] = {'f', 'o', 'o', 'b', 'a', 'r'};
    CHECK(fnv1a64(foobar) == 0x85944171f73967e8ULL);
}
