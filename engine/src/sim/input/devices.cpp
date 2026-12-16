#include "sim/input/devices.hpp"

#include <algorithm>
#include <utility>

namespace obskur::input {

namespace {

struct Named {
    std::string_view name;
    std::uint16_t code;
};

// USB HID usage codes, identical to SDL_Scancode (checked in platform/input_events.cpp).
constexpr Named kKeys[] = {
    {"Return", 40},  {"Escape", 41}, {"Backspace", 42}, {"Tab", 43},     {"Space", 44},
    {"Right", 79},   {"Left", 80},   {"Down", 81},      {"Up", 82},      {"LCtrl", 224},
    {"LShift", 225}, {"LAlt", 226},  {"RCtrl", 228},    {"RShift", 229}, {"RAlt", 230},
};

constexpr Named kMouse[] = {{"Left", 1}, {"Middle", 2}, {"Right", 3}, {"X1", 4}, {"X2", 5}};

constexpr Named kPadButtons[] = {
    {"South", 0},          {"East", 1},    {"West", 2},      {"North", 3},      {"Back", 4},
    {"Guide", 5},          {"Start", 6},   {"LeftStick", 7}, {"RightStick", 8}, {"LeftShoulder", 9},
    {"RightShoulder", 10}, {"DpadUp", 11}, {"DpadDown", 12}, {"DpadLeft", 13},  {"DpadRight", 14},
};

constexpr Named kPadAxes[] = {{"LeftX", 0},  {"LeftY", 1},       {"RightX", 2},
                              {"RightY", 3}, {"LeftTrigger", 4}, {"RightTrigger", 5}};

template <std::size_t N>
std::optional<std::uint16_t> find(const Named (&table)[N], std::string_view name) {
    for (const Named& n : table) {
        if (n.name == name) return n.code;
    }
    return std::nullopt;
}

std::optional<std::uint16_t> parseKey(std::string_view name) {
    if (name.size() == 1) {
        const char c = name[0];
        if (c >= 'A' && c <= 'Z') return static_cast<std::uint16_t>(4 + (c - 'A'));
        if (c >= 'a' && c <= 'z') return static_cast<std::uint16_t>(4 + (c - 'a'));
        if (c >= '1' && c <= '9') return static_cast<std::uint16_t>(30 + (c - '1'));
        if (c == '0') return std::uint16_t{39};
    }
    if (name.size() >= 2 && name.size() <= 3 && name[0] == 'F') {
        int n = 0;
        for (std::size_t i = 1; i < name.size(); ++i) {
            if (name[i] < '0' || name[i] > '9') return std::nullopt;
            n = n * 10 + (name[i] - '0');
        }
        if (n >= 1 && n <= 12) return static_cast<std::uint16_t>(58 + n - 1);
        return std::nullopt;
    }
    return find(kKeys, name);
}

} // namespace

std::optional<std::uint16_t> parseGamepadAxis(std::string_view name) {
    return find(kPadAxes, name);
}

std::optional<Source> parseSource(std::string_view text) {
    const std::size_t colon = text.find(':');
    if (colon == std::string_view::npos) return std::nullopt;
    const std::string_view kind = text.substr(0, colon);
    std::string_view name = text.substr(colon + 1);
    if (kind == "key") {
        if (auto c = parseKey(name)) return Source{Device::Keyboard, *c, 0};
    } else if (kind == "mouse") {
        if (auto c = find(kMouse, name)) return Source{Device::Mouse, *c, 0};
    } else if (kind == "pad") {
        if (auto c = find(kPadButtons, name)) return Source{Device::Gamepad, *c, 0};
        if (!name.empty() && (name.back() == '+' || name.back() == '-')) {
            const std::int8_t sign = name.back() == '+' ? 1 : -1;
            if (auto a = find(kPadAxes, name.substr(0, name.size() - 1))) {
                return Source{Device::GamepadAxis, *a, sign};
            }
        }
    }
    return std::nullopt;
}

Devices::Button* Devices::button(Device d, std::uint16_t code) {
    return const_cast<Button*>(std::as_const(*this).button(d, code));
}

const Devices::Button* Devices::button(Device d, std::uint16_t code) const {
    switch (d) {
    case Device::Keyboard:
        return code < keys_.size() ? &keys_[code] : nullptr;
    case Device::Mouse:
        return code < mouseButtons_.size() ? &mouseButtons_[code] : nullptr;
    case Device::Gamepad:
        return code < padButtons_.size() ? &padButtons_[code] : nullptr;
    case Device::GamepadAxis:
        return nullptr;
    }
    return nullptr;
}

void Devices::press(Device d, std::uint16_t code, bool down) {
    Button* b = button(d, code);
    if (b == nullptr) return;
    if (down && !b->down) lastPressed_ = Source{.device = d, .code = code, .sign = 0};
    if (down && !b->down && b->presses < 255) ++b->presses; // key repeat is not a new press
    b->down = down;
}

void Devices::gamepadAxis(std::uint16_t axis, float value) {
    if (axis >= axes_.size()) return;
    value = std::clamp(value, -1.0f, 1.0f);
    axes_[axis] = value;
    const bool neg = value <= -kAxisPressThreshold;
    const bool pos = value >= kAxisPressThreshold;
    for (int half = 0; half < 2; ++half) {
        Button& b = halfAxes_[axis][static_cast<std::size_t>(half)];
        const bool now = half == 0 ? neg : pos;
        if (now && !b.down) {
            lastPressed_ = Source{.device = Device::GamepadAxis,
                                  .code = axis,
                                  .sign = static_cast<std::int8_t>(half == 0 ? -1 : 1)};
        }
        if (now && !b.down && b.presses < 255) ++b.presses;
        b.down = now;
    }
}

void Devices::gamepadReset() {
    for (Button& b : padButtons_) b.down = false;
    for (std::uint16_t a = 0; a < kGamepadAxisCount; ++a) gamepadAxis(a, 0.0f);
}

void Devices::releaseAll() {
    for (Button& b : keys_) b.down = false;
    for (Button& b : mouseButtons_) b.down = false;
    gamepadReset();
}

bool Devices::down(const Source& s) const {
    if (s.device == Device::GamepadAxis) {
        if (s.code >= kGamepadAxisCount) return false;
        return halfAxes_[s.code][s.sign > 0 ? 1u : 0u].down;
    }
    const Button* b = button(s.device, s.code);
    return b != nullptr && b->down;
}

std::uint8_t Devices::presses(const Source& s) const {
    if (s.device == Device::GamepadAxis) {
        if (s.code >= kGamepadAxisCount) return 0;
        return halfAxes_[s.code][s.sign > 0 ? 1u : 0u].presses;
    }
    const Button* b = button(s.device, s.code);
    return b != nullptr ? b->presses : 0;
}

float Devices::axis(std::uint16_t a) const {
    return a < axes_.size() ? axes_[a] : 0.0f;
}

void Devices::clearEdges() {
    lastPressed_.reset();
    for (Button& b : keys_) b.presses = 0;
    for (Button& b : mouseButtons_) b.presses = 0;
    for (Button& b : padButtons_) b.presses = 0;
    for (auto& halves : halfAxes_) {
        for (Button& b : halves) b.presses = 0;
    }
}

} // namespace obskur::input
