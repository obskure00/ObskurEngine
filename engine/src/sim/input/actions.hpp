#pragma once

#include "sim/input/devices.hpp"

#include <glm/vec2.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Actions and axes (ARCHITECTURE.md §7.6, roadmap M3.4). A binding file names game actions
// ("jump") and 2D axes ("move") and lists the controls that drive them:
//
//   {
//     "actions": {
//       "jump":     ["key:Space", "pad:South"],
//       "interact": ["key:E", "mouse:Left", "pad:West"]
//     },
//     "axes": {
//       "move": {
//         "up":    ["key:W", "key:Up", "pad:DpadUp"],
//         "down":  ["key:S", "key:Down", "pad:DpadDown"],
//         "left":  ["key:A", "key:Left", "pad:DpadLeft"],
//         "right": ["key:D", "key:Right", "pad:DpadRight"],
//         "stick": "pad:Left",           // or "pad:Right"; optional
//         "deadzone": 0.2                // radial, for the stick; optional
//       }
//     }
//   }
//
// Axes are in screen space: x right, y down (stick up and W give y = −1). The player-control
// system turns them into world directions (§4.1).

namespace obskur::input {

struct ActionBinding {
    std::string name;
    std::vector<Source> sources;
};

struct AxisBinding {
    std::string name;
    std::vector<Source> up, down, left, right;
    // The stick's x and y gamepad axes, if one drives this axis.
    std::optional<std::uint16_t> stickX, stickY;
    float deadzone = 0.2f;
};

// A control's name as parseSource reads it ("key:Space", "pad:South", "pad:LeftX+").
std::string sourceName(const Source& s);

struct Bindings {
    std::vector<ActionBinding> actions;
    std::vector<AxisBinding> axes;

    // Parses a binding file. On failure returns nothing and, if error is given, the reason.
    static std::optional<Bindings> fromJson(std::string_view json, std::string* error = nullptr);
    std::string toJson() const;
};

// The engine's default bindings: move (WASD, arrows, d-pad, left stick), jump (Space, South),
// interact (E, West), attack (J, mouse left, East), dodge (K, LShift, North), pause (Escape,
// Start), and the menu actions confirm (Return, Space, South), cancel (Escape, Backspace, East),
// tab_prev (Q, left shoulder) and tab_next (R, right shoulder).
const Bindings& defaultBindings();

// One step's latched input, for recordings and replays (input/recording.hpp): each action's
// Input::kDown | kPressed | kReleased bits and each axis, in the order of a list of names, and
// the mouse.
struct InputFrame {
    std::vector<std::uint8_t> actions;
    std::vector<glm::vec2> axes;
    glm::vec2 mouse{0.0f, 0.0f};
    // Mouse ray at z=0, sampled from the displayed camera on a pointing action.
    std::optional<glm::vec2> cursorGround;
    bool operator==(const InputFrame&) const = default;
};

// The per-step view of the bindings that systems read (§7.1). latch() runs once per fixed step
// before the systems: an action is pressed in the step after its control went down, released in
// the step after it went up, and a press and release that both fall between two steps give
// pressed() and released() in the same step, so a tap is never lost.
class Input {
public:
    Input() = default;
    explicit Input(Bindings bindings) { setBindings(std::move(bindings)); }

    void setBindings(Bindings bindings);
    const Bindings& bindings() const { return bindings_; }

    // Reads the devices into this step's state and clears their edges.
    void latch(Devices& devices, std::optional<glm::vec2> cursorGround = std::nullopt);
    // Takes this step's state from a recorded frame instead (a replay): the frame's actions and
    // axes are matched by name; bound ones it does not name rest. Counts as a step like latch.
    void replay(std::span<const std::string> actionNames, std::span<const std::string> axisNames,
                const InputFrame& frame);
    // This step's state as a frame, in the order of the given names (unknown names rest).
    InputFrame capture(std::span<const std::string> actionNames,
                       std::span<const std::string> axisNames) const;

    static constexpr std::uint8_t kDown = 1;
    static constexpr std::uint8_t kPressed = 2;
    static constexpr std::uint8_t kReleased = 4;
    static constexpr std::uint8_t kPointer = 8;
    // Every action and axis returns to rest (no edges), e.g. when a menu takes input.
    // The next latch restores held controls without repeating consumed presses.
    void reset();

    bool down(std::string_view action) const;
    bool pressed(std::string_view action) const;
    bool released(std::string_view action) const;
    // A 2D axis, length ≤ 1. Unknown names give (0, 0).
    glm::vec2 axis(std::string_view name) const;

    // Only keyboard or mouse presses with a cursor inside the world viewport.
    std::optional<glm::vec2> cursorGround(std::string_view action) const;

    // The control pressed last before this step's latch, if any (rebinding prompts, M9.7).
    std::optional<Source> lastPressed() const { return lastPressed_; }
    // The mouse in window pixels at the last latch.
    glm::vec2 mouse() const { return mouse_; }
    // Fixed steps latched so far.
    std::uint64_t steps() const { return steps_; }

private:
    struct ActionState {
        bool down = false;
        bool pressed = false;
        bool released = false;
        bool pointer = false;
    };
    const ActionState* find(std::string_view action) const;

    Bindings bindings_;
    std::vector<ActionState> actions_;
    std::vector<glm::vec2> axes_;
    glm::vec2 mouse_{0.0f, 0.0f};
    std::optional<Source> lastPressed_;
    std::optional<glm::vec2> cursorGround_;
    std::uint64_t steps_ = 0;
};

} // namespace obskur::input
