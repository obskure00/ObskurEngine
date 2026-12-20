#include "platform/input_events.hpp"

#include "core/log.hpp"
#include "sim/input/devices.hpp"

#include <SDL3/SDL.h>

#include <cstdint>

namespace obskur::platform {

// sim/input uses SDL's numbers without including SDL: check that they agree.
static_assert(SDL_SCANCODE_A == 4 && SDL_SCANCODE_Z == 29 && SDL_SCANCODE_1 == 30 &&
              SDL_SCANCODE_0 == 39 && SDL_SCANCODE_RETURN == 40 && SDL_SCANCODE_ESCAPE == 41 &&
              SDL_SCANCODE_SPACE == 44 && SDL_SCANCODE_F1 == 58 && SDL_SCANCODE_F12 == 69 &&
              SDL_SCANCODE_RIGHT == 79 && SDL_SCANCODE_UP == 82 && SDL_SCANCODE_LCTRL == 224 &&
              SDL_SCANCODE_RALT == 230 && SDL_SCANCODE_COUNT == input::kKeyCount);
static_assert(SDL_BUTTON_LEFT == 1 && SDL_BUTTON_MIDDLE == 2 && SDL_BUTTON_RIGHT == 3 &&
              SDL_BUTTON_X2 == 5);
static_assert(SDL_GAMEPAD_BUTTON_SOUTH == 0 && SDL_GAMEPAD_BUTTON_START == 6 &&
              SDL_GAMEPAD_BUTTON_LEFT_SHOULDER == 9 && SDL_GAMEPAD_BUTTON_DPAD_RIGHT == 14 &&
              SDL_GAMEPAD_BUTTON_COUNT <= input::kGamepadButtonCount);
static_assert(SDL_GAMEPAD_AXIS_LEFTX == 0 && SDL_GAMEPAD_AXIS_RIGHTY == 3 &&
              SDL_GAMEPAD_AXIS_RIGHT_TRIGGER == 5 &&
              SDL_GAMEPAD_AXIS_COUNT == input::kGamepadAxisCount);

void GamepadRumble::observe(const SDL_Event& event) {
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        if (active_ != event.gbutton.which) stop();
        active_ = event.gbutton.which;
    } else if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION &&
               (event.gaxis.value > 16384 || event.gaxis.value < -16384)) {
        if (active_ != event.gaxis.which) stop();
        active_ = event.gaxis.which;
    } else if (event.type == SDL_EVENT_GAMEPAD_REMOVED && active_ == event.gdevice.which) {
        active_ = 0;
    } else if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        stop();
        active_ = 0;
    }
}

bool GamepadRumble::pulse(bool heavy, bool virtualOnly) const {
    if (virtualOnly && (!active_ || !SDL_IsJoystickVirtual(active_))) return false;
    SDL_Gamepad* pad = active_ ? SDL_GetGamepadFromID(active_) : nullptr;
    return pad &&
           SDL_RumbleGamepad(pad, heavy ? 32000 : 15000, heavy ? 21000 : 9000, heavy ? 100 : 60);
}

void GamepadRumble::stop() const {
    if (active_) {
        if (auto* pad = SDL_GetGamepadFromID(active_)) SDL_RumbleGamepad(pad, 0, 0, 0);
    }
}

bool applyInputEvent(const SDL_Event& event, input::Devices& devices) {
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        devices.keyDown(static_cast<std::uint16_t>(event.key.scancode));
        return true;
    case SDL_EVENT_KEY_UP:
        devices.keyUp(static_cast<std::uint16_t>(event.key.scancode));
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        devices.mouseButton(event.button.button, event.button.down);
        return true;
    case SDL_EVENT_MOUSE_MOTION:
        devices.mouseMove({event.motion.x, event.motion.y});
        return true;
    case SDL_EVENT_GAMEPAD_ADDED:
        if (SDL_OpenGamepad(event.gdevice.which) == nullptr) {
            log::warn("could not open gamepad: {}", SDL_GetError());
        }
        return true;
    case SDL_EVENT_GAMEPAD_REMOVED:
        if (SDL_Gamepad* pad = SDL_GetGamepadFromID(event.gdevice.which)) SDL_CloseGamepad(pad);
        devices.gamepadReset();
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        devices.gamepadButton(event.gbutton.button, event.gbutton.down);
        return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        // SDL gives −32768..32767 (triggers 0..32767).
        const float v = static_cast<float>(event.gaxis.value) / 32767.0f;
        devices.gamepadAxis(event.gaxis.axis, v);
        return true;
    }
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        devices.releaseAll();
        return true;
    default:
        return false;
    }
}

} // namespace obskur::platform
