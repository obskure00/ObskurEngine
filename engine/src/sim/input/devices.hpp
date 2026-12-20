#pragma once

#include <glm/vec2.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

// Raw input devices (ARCHITECTURE.md §7.6, roadmap M3.4). Headless: the platform layer turns SDL
// events into these calls (platform/input_events.hpp), and tests call them directly.
//
// Codes are SDL3's own numbers, which are stable: keys are USB HID scancodes (SDL_Scancode),
// mouse buttons are 1 left, 2 middle, 3 right, 4 and 5 the side buttons (SDL_BUTTON_*), and
// gamepad buttons and axes follow SDL_GamepadButton and SDL_GamepadAxis. platform/ checks the
// values against SDL's headers at compile time.

namespace obskur::input {

enum class Device : std::uint8_t { Keyboard, Mouse, Gamepad, GamepadAxis };

inline constexpr std::size_t kKeyCount = 512;    // SDL_SCANCODE_COUNT
inline constexpr std::size_t kMouseButtonCount = 8;
inline constexpr std::size_t kGamepadButtonCount = 32;
inline constexpr std::size_t kGamepadAxisCount = 6;

// One physical control: a key, a mouse button, a gamepad button, or one direction of a gamepad
// axis (sign +1 or −1; a half-axis acts as a button past the press threshold).
struct Source {
    Device device = Device::Keyboard;
    std::uint16_t code = 0;
    std::int8_t sign = 0; // GamepadAxis only: which half

    friend bool operator==(const Source&, const Source&) = default;
};

// Parses "key:Space", "mouse:Left", "pad:South" or "pad:LeftX+" (a half-axis). Key names are the
// SDL scancode names without the prefix (A–Z, 0–9, Space, Return, Escape, Tab, Backspace,
// Left, Right, Up, Down, F1–F12, LShift, RShift, LCtrl, RCtrl, LAlt, RAlt).
std::optional<Source> parseSource(std::string_view text);

// Gamepad axes by name ("LeftX", "LeftY", "RightX", "RightY", "LeftTrigger", "RightTrigger").
std::optional<std::uint16_t> parseGamepadAxis(std::string_view name);

// Current device state plus the edges since the last latch, so a press and release that both
// happen between two fixed steps are still seen (§7.1: edges are latched per fixed step).
class Devices {
public:
    void keyDown(std::uint16_t scancode) { press(Device::Keyboard, scancode, true); }
    void keyUp(std::uint16_t scancode) { press(Device::Keyboard, scancode, false); }
    void mouseButton(std::uint16_t button, bool down) { press(Device::Mouse, button, down); }
    void mouseMove(glm::vec2 windowPixel) {
        mouse_ = windowPixel;
        hasMouse_ = true;
    }
    void gamepadButton(std::uint16_t button, bool down) { press(Device::Gamepad, button, down); }
    // value in [−1, 1] (triggers [0, 1]).
    void gamepadAxis(std::uint16_t axis, float value);
    // All gamepad state returns to rest (the gamepad was removed).
    void gamepadReset();
    // Everything returns to rest (the window lost focus): held controls release.
    void releaseAll();

    // Whether the source is held now. A half-axis is held past kAxisPressThreshold.
    bool down(const Source& s) const;
    // Presses since the last clearEdges().
    std::uint8_t presses(const Source& s) const;
    // The analogue value of an axis, [−1, 1].
    float axis(std::uint16_t axis) const;
    bool hasMouse() const { return hasMouse_; }
    glm::vec2 mouse() const { return mouse_; }

    // Forgets the edges; called after every latch.
    void clearEdges();
    // The last key, mouse button, gamepad button or half-axis pressed since clearEdges() (for
    // rebinding prompts, M9.7).
    std::optional<Source> lastPressed() const { return lastPressed_; }

    static constexpr float kAxisPressThreshold = 0.5f;

private:
    struct Button {
        bool down = false;
        std::uint8_t presses = 0; // saturates at 255
    };
    Button* button(Device d, std::uint16_t code);
    const Button* button(Device d, std::uint16_t code) const;
    void press(Device d, std::uint16_t code, bool down);

    std::array<Button, kKeyCount> keys_{};
    std::array<Button, kMouseButtonCount> mouseButtons_{};
    std::array<Button, kGamepadButtonCount> padButtons_{};
    std::array<float, kGamepadAxisCount> axes_{};
    // Half-axes as buttons: [axis][0 = negative, 1 = positive].
    std::array<std::array<Button, 2>, kGamepadAxisCount> halfAxes_{};
    bool hasMouse_ = false;
    glm::vec2 mouse_{0.0f, 0.0f};
    std::optional<Source> lastPressed_;
};

} // namespace obskur::input
