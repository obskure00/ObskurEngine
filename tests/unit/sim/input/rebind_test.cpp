#include "sim/input/actions.hpp"
#include "sim/input/devices.hpp"
#include "sim/input/rebind.hpp"

#include <doctest/doctest.h>

#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

using namespace obskur::input;

namespace {

Source src(const char* name) {
    return parseSource(name).value();
}

const std::vector<std::string> kSlots = {"move.up", "move.down", "move.left", "move.right",
                                         "jump",    "interact",  "attack",    "dodge"};

} // namespace

TEST_CASE("slots name actions and the directions of an axis") {
    Bindings b = defaultBindings();
    REQUIRE(slotSources(b, "jump") != nullptr);
    REQUIRE(slotSources(b, "move.up") != nullptr);
    CHECK(slotSources(b, "move.sideways") == nullptr);
    CHECK(slotSources(b, "nope") == nullptr);
    CHECK(slotControl(b, "jump", ControlKind::KeyboardMouse) == src("key:Space"));
    CHECK(slotControl(b, "jump", ControlKind::Gamepad) == src("pad:South"));
    CHECK(slotControl(b, "move.up", ControlKind::Gamepad) == src("pad:DpadUp"));
    CHECK(kindOf(src("pad:LeftX+")) == ControlKind::Gamepad);
    CHECK(kindOf(src("mouse:Left")) == ControlKind::KeyboardMouse);
}

TEST_CASE("rebinding a free control replaces the slot's control of that kind only") {
    Bindings b = defaultBindings();
    const Rebind r = rebind(b, "jump", src("key:F"), kSlots);
    CHECK(r.result == RebindResult::Bound);
    CHECK(*slotSources(b, "jump") == std::vector<Source>{src("pad:South"), src("key:F")});

    // An axis direction keeps its gamepad control and loses both of its keys (W and Up).
    CHECK(rebind(b, "move.up", src("key:I"), kSlots).result == RebindResult::Bound);
    CHECK(*slotSources(b, "move.up") == std::vector<Source>{src("pad:DpadUp"), src("key:I")});
    CHECK(rebind(b, "move.up", src("pad:North"), kSlots).result == RebindResult::Swapped);
    CHECK(slotControl(b, "dodge", ControlKind::Gamepad) == src("pad:DpadUp"));
    CHECK(*slotSources(b, "move.up") == std::vector<Source>{src("key:I"), src("pad:North")});

    // Unknown slots are rejected.
    CHECK(rebind(b, "fly", src("key:G"), kSlots).result == RebindResult::Rejected);
}

TEST_CASE("a conflicting control is swapped, or rejected when swapping is off") {
    Bindings b = defaultBindings();
    const Source oldJumpKey = src("key:Space");

    Rebind r = rebind(b, "jump", src("key:E"), kSlots, false);
    CHECK(r.result == RebindResult::Rejected);
    CHECK(r.other == "interact");
    CHECK(slotControl(b, "jump", ControlKind::KeyboardMouse) == oldJumpKey);

    r = rebind(b, "jump", src("key:E"), kSlots);
    CHECK(r.result == RebindResult::Swapped);
    CHECK(r.other == "interact");
    CHECK(slotControl(b, "jump", ControlKind::KeyboardMouse) == src("key:E"));
    CHECK(slotControl(b, "interact", ControlKind::KeyboardMouse) == oldJumpKey);
    CHECK(conflicts(b, src("key:E"), kSlots, "jump").empty());

    // Gamepad swaps leave the keys alone.
    r = rebind(b, "dodge", src("pad:South"), kSlots);
    CHECK(r.result == RebindResult::Swapped);
    CHECK(r.other == "jump");
    CHECK(slotControl(b, "jump", ControlKind::Gamepad) == src("pad:North"));
    CHECK(slotControl(b, "jump", ControlKind::KeyboardMouse) == src("key:E"));

    // Slots outside the list (menu actions) may share controls: confirm keeps Space and South.
    CHECK(conflicts(b, src("pad:South"), kSlots, "").size() == 1);
    CHECK(slotControl(b, "confirm", ControlKind::Gamepad) == src("pad:South"));
}

TEST_CASE("a swap into a slot with no control of the kind just removes it there") {
    Bindings b = defaultBindings();
    std::vector<Source>& jump = *slotSources(b, "jump");
    jump = {src("pad:South")}; // no key
    const Rebind r = rebind(b, "jump", src("key:J"), kSlots);
    CHECK(r.result == RebindResult::Swapped);
    CHECK(r.other == "attack");
    CHECK(*slotSources(b, "attack") == std::vector<Source>{src("mouse:Left"), src("pad:East")});
}

TEST_CASE("rebound bindings survive the JSON round trip") {
    Bindings b = defaultBindings();
    rebind(b, "jump", src("pad:West"), kSlots);
    rebind(b, "move.left", src("key:H"), kSlots);
    const auto back = Bindings::fromJson(b.toJson());
    REQUIRE(back);
    CHECK(slotControl(*back, "jump", ControlKind::Gamepad) == src("pad:West"));
    CHECK(slotControl(*back, "interact", ControlKind::Gamepad) == src("pad:South"));
    CHECK(slotControl(*back, "move.left", ControlKind::KeyboardMouse) == src("key:H"));
}

TEST_CASE("the last control pressed is kept until the edges clear, and latched") {
    Devices d;
    CHECK_FALSE(d.lastPressed());
    d.keyDown(44);
    d.keyUp(44);
    CHECK(d.lastPressed() == src("key:Space"));
    d.keyDown(8); // E, held
    d.gamepadButton(1, true);
    CHECK(d.lastPressed() == src("pad:East"));
    d.keyDown(8); // a repeat of a held key is no press
    CHECK(d.lastPressed() == src("pad:East"));
    d.gamepadAxis(5, 0.9f);
    CHECK(d.lastPressed() == src("pad:RightTrigger+"));

    Input in(defaultBindings());
    in.latch(d);
    CHECK(in.lastPressed() == src("pad:RightTrigger+"));
    CHECK_FALSE(d.lastPressed());
    in.latch(d);
    CHECK_FALSE(in.lastPressed());
}

TEST_CASE("Captured controls must survive the binding file before replacing a slot") {
    Input input(defaultBindings());
    Devices devices;
    Bindings b = defaultBindings();
    const auto original = b.toJson();
    devices.keyDown(78); // Page Down has no binding name
    input.latch(devices);
    REQUIRE(input.lastPressed());
    CHECK(rebind(b, "interact", *input.lastPressed(), {}).result == RebindResult::Rejected);
    CHECK(b.toJson() == original);
    CHECK(Bindings::fromJson(b.toJson()).has_value());
    devices.keyUp(78);
    devices.keyDown(19); // P
    input.latch(devices);
    REQUIRE(input.lastPressed() == src("key:P"));
    REQUIRE(rebind(b, "interact", *input.lastPressed(), {}).result == RebindResult::Bound);
    const auto restored = Bindings::fromJson(b.toJson());
    REQUIRE(restored);
    CHECK(slotControl(*restored, "interact", ControlKind::KeyboardMouse) == src("key:P"));
}

TEST_CASE("A rejected control never changes the target or any swap participants") {
    Bindings b = defaultBindings();
    const Source unnamed{Device::Keyboard, 78, 0};
    auto& jump = *slotSources(b, "jump");
    auto& left = *slotSources(b, "move.left");
    jump = {unnamed};
    left = {unnamed};
    const auto original = b.toJson();
    SUBCASE("the incoming control is unnamed") {
        CHECK(rebind(b, "interact", unnamed, kSlots).result == RebindResult::Rejected);
    }
    SUBCASE("a named control would move an unnamed control into another slot") {
        CHECK(rebind(b, "move.left", src("key:E"), kSlots).result == RebindResult::Rejected);
    }
    CHECK(b.toJson() == original);
    CHECK(jump == std::vector<Source>{unnamed});
    CHECK(left == std::vector<Source>{unnamed});
    CHECK(slotControl(b, "interact", ControlKind::KeyboardMouse) == src("key:E"));
}
