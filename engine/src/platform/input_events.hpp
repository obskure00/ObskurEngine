#pragma once

union SDL_Event;

namespace obskur::input {
class Devices;
}

namespace obskur::platform {

// Feeds one SDL event into the input devices (ARCHITECTURE.md §7.6): keys by scancode, mouse
// buttons and motion, gamepad buttons and axes. Opens gamepads as they are connected and resets
// the gamepad state when one is removed; releases everything when the window loses focus, so no
// control stays stuck down. Returns true if the event was an input event.
bool applyInputEvent(const SDL_Event& event, input::Devices& devices);

} // namespace obskur::platform
