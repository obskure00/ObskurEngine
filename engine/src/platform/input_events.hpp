#pragma once

#include <cstdint>

union SDL_Event;

namespace obskur::input {
class Devices;
}

namespace obskur::platform {

// Route feedback to the last deliberately used pad. Never retain an SDL pointer
// across a disconnect or send a pulse to every attached device.
class GamepadRumble {
public:
    void observe(const SDL_Event& event);
    bool pulse(bool heavy, bool virtualOnly = false) const;
    void stop() const;

private:
    std::uint32_t active_ = 0;
};

// Feeds one SDL event into the input devices (ARCHITECTURE.md §7.6): keys by scancode, mouse
// buttons and motion, gamepad buttons and axes. Opens gamepads as they are connected and resets
// the gamepad state when one is removed; releases everything when the window loses focus, so no
// control stays stuck down. Returns true if the event was an input event.
bool applyInputEvent(const SDL_Event& event, input::Devices& devices);

} // namespace obskur::platform
