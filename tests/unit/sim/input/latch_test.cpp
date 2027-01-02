#include "sim/input/actions.hpp"
#include "sim/input/devices.hpp"
#include "sim/input/rebind.hpp"

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace obskur::input;

TEST_CASE("A held menu control stays down without a second press after reset") {
    Input input(defaultBindings());
    Devices devices;
    devices.keyDown(40); // Return
    input.latch(devices);
    REQUIRE(input.pressed("confirm"));
    input.reset();
    CHECK_FALSE(input.down("confirm"));
    input.latch(devices);
    CHECK(input.down("confirm"));
    CHECK_FALSE(input.pressed("confirm"));
    CHECK_FALSE(input.released("confirm"));

    devices.keyUp(40);
    input.latch(devices);
    CHECK(input.released("confirm"));
    CHECK_FALSE(input.down("confirm"));
    input.reset();
    devices.keyDown(40);
    devices.keyUp(40);
    input.latch(devices);
    CHECK(input.pressed("confirm"));
    CHECK(input.released("confirm"));
    CHECK_FALSE(input.down("confirm"));
}

TEST_CASE("Reset preserves fresh pointer presses and never recreates consumed edges") {
    Input input(defaultBindings());
    Devices devices;
    const glm::vec2 point{10, 20};
    devices.mouseButton(1, true);
    input.latch(devices, point);
    REQUIRE(input.cursorGround("attack") == point);
    input.reset();
    input.latch(devices, point);
    CHECK(input.down("attack"));
    CHECK_FALSE(input.pressed("attack"));
    CHECK_FALSE(input.cursorGround("attack"));
    devices.releaseAll();
    input.latch(devices);
    CHECK(input.released("attack"));
    devices.mouseButton(1, true);
    input.reset();
    input.latch(devices, point);
    CHECK(input.pressed("attack"));
    CHECK(input.cursorGround("attack") == point);
}

TEST_CASE("Gamepad holds and overlapping sources keep a single action edge") {
    Input input(defaultBindings());
    Devices devices;
    devices.gamepadButton(0, true);
    input.latch(devices);
    REQUIRE(input.pressed("confirm"));
    input.reset();
    input.latch(devices);
    CHECK(input.down("confirm"));
    CHECK_FALSE(input.pressed("confirm"));
    devices.keyDown(40);
    input.latch(devices);
    CHECK_FALSE(input.pressed("confirm"));
    devices.gamepadReset();
    input.latch(devices);
    CHECK(input.down("confirm"));
    CHECK_FALSE(input.released("confirm"));
    devices.releaseAll();
    input.latch(devices);
    CHECK(input.released("confirm"));
}

TEST_CASE("Rebinding a held half-axis does not press it again or change replay edges") {
    Bindings bindings = defaultBindings();
    Input input(bindings);
    Devices devices;
    devices.gamepadAxis(5, 0.9f);
    input.latch(devices);
    REQUIRE(input.lastPressed());
    REQUIRE(rebind(bindings, "attack", *input.lastPressed(), {}).result == RebindResult::Bound);
    input.setBindings(bindings);
    input.latch(devices);
    CHECK(input.down("attack"));
    CHECK_FALSE(input.pressed("attack"));
    const std::vector<std::string> names{"attack"};
    const InputFrame held = input.capture(names, {});
    REQUIRE(held.actions.size() == 1);
    CHECK(held.actions[0] == Input::kDown);
    devices.gamepadAxis(5, 0.0f);
    input.latch(devices);
    CHECK(input.released("attack"));
    devices.gamepadAxis(5, 0.9f);
    input.latch(devices);
    REQUIRE(input.pressed("attack"));
    const InputFrame press = input.capture(names, {});
    input.reset();
    input.replay(names, {}, press);
    CHECK(input.pressed("attack"));
    input.replay(names, {}, held);
    CHECK(input.down("attack"));
    CHECK_FALSE(input.pressed("attack"));
}
