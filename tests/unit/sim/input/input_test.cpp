#include "sim/input/actions.hpp"
#include "sim/input/devices.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>

using namespace obskur::input;

namespace {

constexpr std::uint16_t kSpace = 44;
constexpr std::uint16_t kW = 26;
constexpr std::uint16_t kA = 4;
constexpr std::uint16_t kD = 7;
constexpr std::uint16_t kE = 8;
constexpr std::uint16_t kPadSouth = 0;
constexpr std::uint16_t kPadDpadUp = 11;
constexpr std::uint16_t kLeftX = 0;
constexpr std::uint16_t kLeftY = 1;
constexpr std::uint16_t kRightTrigger = 5;

} // namespace

TEST_CASE("parseSource reads keys, mouse buttons, gamepad buttons and half-axes") {
    CHECK(parseSource("key:Space") == Source{Device::Keyboard, 44, 0});
    CHECK(parseSource("key:W") == Source{Device::Keyboard, kW, 0});
    CHECK(parseSource("key:w") == Source{Device::Keyboard, kW, 0});
    CHECK(parseSource("key:0") == Source{Device::Keyboard, 39, 0});
    CHECK(parseSource("key:F12") == Source{Device::Keyboard, 69, 0});
    CHECK(parseSource("key:LShift") == Source{Device::Keyboard, 225, 0});
    CHECK(parseSource("mouse:Right") == Source{Device::Mouse, 3, 0});
    CHECK(parseSource("pad:South") == Source{Device::Gamepad, 0, 0});
    CHECK(parseSource("pad:DpadRight") == Source{Device::Gamepad, 14, 0});
    CHECK(parseSource("pad:RightTrigger+") == Source{Device::GamepadAxis, 5, 1});
    CHECK(parseSource("pad:LeftY-") == Source{Device::GamepadAxis, 1, -1});
    CHECK_FALSE(parseSource("key:F13"));
    CHECK_FALSE(parseSource("key:Nope"));
    CHECK_FALSE(parseSource("Space"));
    CHECK_FALSE(parseSource("pad:LeftX"));
    CHECK_FALSE(parseSource("joystick:South"));
}

TEST_CASE("Bindings load from JSON, report errors and round-trip") {
    std::string error;
    const auto b = Bindings::fromJson(R"({
        "actions": { "jump": ["key:Space", "pad:South"], "fire": "pad:RightTrigger+" },
        "axes": { "move": { "up": ["key:W"], "left": ["key:A"], "right": ["key:D"],
                            "stick": "pad:Left", "deadzone": 0.25 } } })",
                                      &error);
    REQUIRE_MESSAGE(b.has_value(), error);
    REQUIRE(b->actions.size() == 2u);
    CHECK(b->actions[0].name == "fire"); // object keys come back sorted
    CHECK(b->actions[1].sources.size() == 2u);
    REQUIRE(b->axes.size() == 1u);
    CHECK(b->axes[0].stickX == std::uint16_t{0});
    CHECK(b->axes[0].stickY == std::uint16_t{1});
    CHECK(b->axes[0].deadzone == doctest::Approx(0.25f));
    CHECK(b->axes[0].down.empty());

    const auto again = Bindings::fromJson(b->toJson(), &error);
    REQUIRE_MESSAGE(again.has_value(), error);
    CHECK(again->actions[1].sources == b->actions[1].sources);
    CHECK(again->axes[0].left == b->axes[0].left);
    CHECK(again->axes[0].stickX == b->axes[0].stickX);

    CHECK_FALSE(Bindings::fromJson("{ nope", &error));
    CHECK(error == "not valid JSON");
    CHECK_FALSE(Bindings::fromJson(R"({"actions": {"jump": ["key:Hyper"]}})", &error));
    CHECK(error.find("key:Hyper") != std::string::npos);
    CHECK_FALSE(Bindings::fromJson(R"({"axes": {"move": {"stick": "pad:Middle"}}})", &error));
    CHECK_FALSE(Bindings::fromJson(R"({"axes": {"move": {"deadzone": 1.5}}})", &error));
    CHECK(defaultBindings().actions.size() == 11u);
    CHECK(defaultBindings().axes.size() == 1u);
}

TEST_CASE("Synthetic key events become pressed, down and released per step") {
    Devices devices;
    Input input(defaultBindings());

    input.latch(devices);
    CHECK_FALSE(input.down("jump"));
    CHECK_FALSE(input.pressed("jump"));

    devices.keyDown(kSpace);
    input.latch(devices);
    CHECK(input.pressed("jump"));
    CHECK(input.down("jump"));
    CHECK_FALSE(input.released("jump"));

    devices.keyDown(kSpace); // key repeat: not a new press
    input.latch(devices);
    CHECK_FALSE(input.pressed("jump"));
    CHECK(input.down("jump"));

    devices.keyUp(kSpace);
    input.latch(devices);
    CHECK(input.released("jump"));
    CHECK_FALSE(input.down("jump"));
    CHECK_FALSE(input.pressed("jump"));

    input.latch(devices);
    CHECK_FALSE(input.released("jump"));
    CHECK(input.steps() == 5u);
    CHECK_FALSE(input.pressed("no-such-action"));
}

TEST_CASE("A tap between two steps is never lost") {
    Devices devices;
    Input input(defaultBindings());
    devices.keyDown(kE);
    devices.keyUp(kE);
    input.latch(devices);
    CHECK(input.pressed("interact"));
    CHECK(input.released("interact"));
    CHECK_FALSE(input.down("interact"));
    input.latch(devices);
    CHECK_FALSE(input.pressed("interact"));
    CHECK_FALSE(input.released("interact"));

    // Two sources of one action: holding one while tapping the other is no new press.
    devices.keyDown(kSpace);
    input.latch(devices);
    CHECK(input.pressed("jump"));
    devices.gamepadButton(kPadSouth, true);
    devices.gamepadButton(kPadSouth, false);
    input.latch(devices);
    CHECK_FALSE(input.pressed("jump"));
    CHECK(input.down("jump"));
}

TEST_CASE("Axes combine keys and the stick with a radial dead zone") {
    Devices devices;
    Input input(defaultBindings());

    devices.keyDown(kW);
    input.latch(devices);
    CHECK(input.axis("move").x == 0.0f);
    CHECK(input.axis("move").y == -1.0f); // screen space: up is −y

    devices.keyDown(kD);
    input.latch(devices);
    const glm::vec2 diag = input.axis("move");
    CHECK(diag.x == doctest::Approx(std::sqrt(0.5f)));
    CHECK(diag.y == doctest::Approx(-std::sqrt(0.5f)));

    devices.keyDown(kA); // left and right cancel
    input.latch(devices);
    CHECK(input.axis("move").x == 0.0f);
    devices.keyUp(kA);
    devices.keyUp(kD);
    devices.keyUp(kW);

    devices.gamepadAxis(kLeftX, 0.1f); // inside the dead zone
    input.latch(devices);
    CHECK(input.axis("move") == glm::vec2{0.0f, 0.0f});

    devices.gamepadAxis(kLeftX, 0.6f);
    input.latch(devices);
    CHECK(input.axis("move").x == doctest::Approx((0.6f - 0.2f) / 0.8f));

    devices.gamepadAxis(kLeftX, 1.0f);
    devices.gamepadAxis(kLeftY, 1.0f);
    input.latch(devices);
    const glm::vec2 full = input.axis("move");
    CHECK(std::sqrt(full.x * full.x + full.y * full.y) == doctest::Approx(1.0f));

    devices.gamepadButton(kPadDpadUp, true); // d-pad up + stick down-right
    input.latch(devices);
    const glm::vec2 mixed = input.axis("move");
    CHECK(std::sqrt(mixed.x * mixed.x + mixed.y * mixed.y) <= 1.0001f);

    devices.gamepadReset();
    input.latch(devices);
    CHECK(input.axis("move") == glm::vec2{0.0f, 0.0f});
    CHECK(input.axis("unknown") == glm::vec2{0.0f, 0.0f});
}

TEST_CASE("Half-axes act as buttons, mouse buttons and focus loss") {
    Devices devices;
    Input input(*Bindings::fromJson(
        R"({"actions": {"fire": ["pad:RightTrigger+"], "attack": ["mouse:Left"]}})"));
    devices.gamepadAxis(kRightTrigger, 0.3f);
    input.latch(devices);
    CHECK_FALSE(input.down("fire"));
    devices.gamepadAxis(kRightTrigger, 0.9f);
    input.latch(devices);
    CHECK(input.pressed("fire"));

    devices.mouseButton(1, true);
    devices.mouseMove({12.0f, 34.0f});
    input.latch(devices);
    CHECK(input.pressed("attack"));
    CHECK(input.mouse() == glm::vec2{12.0f, 34.0f});

    devices.releaseAll();
    input.latch(devices);
    CHECK(input.released("fire"));
    CHECK(input.released("attack"));

    devices.mouseButton(1, true);
    input.latch(devices);
    input.reset();
    CHECK_FALSE(input.down("attack"));
    CHECK_FALSE(input.pressed("attack"));
}

TEST_CASE("Systems read the latched input through SystemContext") {
    obskur::scene::Scene scene;
    Devices devices;
    int jumps = 0;
    scene.systems().add(obskur::scene::Phase::Gameplay, "jump",
                        [&](obskur::scene::SystemContext& ctx) {
                            if (ctx.input.pressed("jump")) ++jumps;
                        });
    devices.keyDown(kSpace);
    for (int i = 0; i < 3; ++i) {
        scene.input().latch(devices);
        scene.step(1.0f / 60.0f);
    }
    CHECK(jumps == 1);
}
