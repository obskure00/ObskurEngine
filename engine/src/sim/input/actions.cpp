#include "sim/input/actions.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <utility>

namespace obskur::input {

namespace {

using nlohmann::json;

bool fail(std::string* error, std::string message) {
    if (error != nullptr) *error = std::move(message);
    return false;
}

bool readSources(const json& list, std::string_view where, std::vector<Source>& out,
                 std::string* error) {
    if (list.is_string()) {
        const auto s = parseSource(list.get<std::string>());
        if (!s)
            return fail(error, std::string(where) + ": unknown control \"" +
                                   list.get<std::string>() + "\"");
        out.push_back(*s);
        return true;
    }
    if (!list.is_array()) return fail(error, std::string(where) + ": expected a list of controls");
    for (const json& item : list) {
        if (!item.is_string()) return fail(error, std::string(where) + ": controls are strings");
        const auto s = parseSource(item.get<std::string>());
        if (!s) {
            return fail(error, std::string(where) + ": unknown control \"" +
                                   item.get<std::string>() + "\"");
        }
        out.push_back(*s);
    }
    return true;
}

json sourcesJson(const std::vector<Source>& sources) {
    json list = json::array();
    for (const Source& s : sources) list.push_back(sourceName(s));
    return list;
}

} // namespace

std::string sourceName(const Source& s) {
    // The reverse of parseSource, for toJson(): try every name in the parser's vocabulary.
    static const char* const kKinds[] = {"key:", "mouse:", "pad:"};
    static const char* const kNames[] = {"Return",
                                         "Escape",
                                         "Backspace",
                                         "Tab",
                                         "Space",
                                         "Right",
                                         "Left",
                                         "Down",
                                         "Up",
                                         "LCtrl",
                                         "LShift",
                                         "LAlt",
                                         "RCtrl",
                                         "RShift",
                                         "RAlt",
                                         "Middle",
                                         "X1",
                                         "X2",
                                         "South",
                                         "East",
                                         "West",
                                         "North",
                                         "Back",
                                         "Guide",
                                         "Start",
                                         "LeftStick",
                                         "RightStick",
                                         "LeftShoulder",
                                         "RightShoulder",
                                         "DpadUp",
                                         "DpadDown",
                                         "DpadLeft",
                                         "DpadRight",
                                         "LeftX+",
                                         "LeftX-",
                                         "LeftY+",
                                         "LeftY-",
                                         "RightX+",
                                         "RightX-",
                                         "RightY+",
                                         "RightY-",
                                         "LeftTrigger+",
                                         "LeftTrigger-",
                                         "RightTrigger+",
                                         "RightTrigger-",
                                         "F1",
                                         "F2",
                                         "F3",
                                         "F4",
                                         "F5",
                                         "F6",
                                         "F7",
                                         "F8",
                                         "F9",
                                         "F10",
                                         "F11",
                                         "F12"};
    for (const char* kind : kKinds) {
        for (const char* name : kNames) {
            const std::string text = std::string(kind) + name;
            if (parseSource(text) == s) return text;
        }
        for (char c = 'A'; c <= 'Z'; ++c) {
            const std::string text = std::string(kind) + c;
            if (parseSource(text) == s) return text;
        }
        for (char c = '0'; c <= '9'; ++c) {
            const std::string text = std::string(kind) + c;
            if (parseSource(text) == s) return text;
        }
    }
    return "?";
}

std::optional<Bindings> Bindings::fromJson(std::string_view text, std::string* error) {
    const json root = json::parse(text, nullptr, false);
    if (root.is_discarded()) {
        fail(error, "not valid JSON");
        return std::nullopt;
    }
    if (!root.is_object()) {
        fail(error, "the binding file must be a JSON object");
        return std::nullopt;
    }
    Bindings b;
    if (const auto it = root.find("actions"); it != root.end()) {
        if (!it->is_object()) {
            fail(error, "\"actions\" must be an object");
            return std::nullopt;
        }
        for (const auto& [name, list] : it->items()) {
            ActionBinding a{name, {}};
            if (!readSources(list, "action " + name, a.sources, error)) return std::nullopt;
            b.actions.push_back(std::move(a));
        }
    }
    if (const auto it = root.find("axes"); it != root.end()) {
        if (!it->is_object()) {
            fail(error, "\"axes\" must be an object");
            return std::nullopt;
        }
        for (const auto& [name, def] : it->items()) {
            if (!def.is_object()) {
                fail(error, "axis " + name + " must be an object");
                return std::nullopt;
            }
            AxisBinding a;
            a.name = name;
            const std::pair<const char*, std::vector<Source>*> dirs[] = {
                {"up", &a.up}, {"down", &a.down}, {"left", &a.left}, {"right", &a.right}};
            for (const auto& [key, out] : dirs) {
                if (const auto d = def.find(key); d != def.end()) {
                    if (!readSources(*d, "axis " + name + "." + key, *out, error))
                        return std::nullopt;
                }
            }
            if (const auto st = def.find("stick"); st != def.end()) {
                const std::string stick = st->is_string() ? st->get<std::string>() : "";
                if (stick == "pad:Left") {
                    a.stickX = 0;
                    a.stickY = 1;
                } else if (stick == "pad:Right") {
                    a.stickX = 2;
                    a.stickY = 3;
                } else {
                    fail(error, "axis " + name + ".stick must be \"pad:Left\" or \"pad:Right\"");
                    return std::nullopt;
                }
            }
            if (const auto dz = def.find("deadzone"); dz != def.end()) {
                if (!dz->is_number() || dz->get<float>() < 0.0f || dz->get<float>() >= 1.0f) {
                    fail(error, "axis " + name + ".deadzone must be a number in [0, 1)");
                    return std::nullopt;
                }
                a.deadzone = dz->get<float>();
            }
            b.axes.push_back(std::move(a));
        }
    }
    return b;
}

std::string Bindings::toJson() const {
    json root = json::object();
    json actionsJson = json::object();
    for (const ActionBinding& a : actions) actionsJson[a.name] = sourcesJson(a.sources);
    json axesJson = json::object();
    for (const AxisBinding& a : axes) {
        json def = json::object();
        def["up"] = sourcesJson(a.up);
        def["down"] = sourcesJson(a.down);
        def["left"] = sourcesJson(a.left);
        def["right"] = sourcesJson(a.right);
        if (a.stickX) def["stick"] = *a.stickX == 0 ? "pad:Left" : "pad:Right";
        def["deadzone"] = a.deadzone;
        axesJson[a.name] = def;
    }
    root["actions"] = actionsJson;
    root["axes"] = axesJson;
    return root.dump(2);
}

const Bindings& defaultBindings() {
    static const Bindings bindings = *Bindings::fromJson(R"({
      "actions": {
        "jump":     ["key:Space", "pad:South"],
        "interact": ["key:E", "pad:West"],
        "attack":   ["key:J", "mouse:Left", "pad:East"],
        "dodge":    ["key:K", "key:LShift", "pad:North"],
        "pause":    ["key:Escape", "pad:Start"],
        "confirm":  ["key:Return", "key:Space", "pad:South"],
        "cancel":   ["key:Escape", "key:Backspace", "pad:East"],
        "tab_prev": ["key:Q", "pad:LeftShoulder"],
        "tab_next": ["key:R", "pad:RightShoulder"],
        "quick1":   ["key:1", "pad:LeftStick"],
        "quick2":   ["key:2", "pad:RightStick"]
      },
      "axes": {
        "move": {
          "up":    ["key:W", "key:Up", "pad:DpadUp"],
          "down":  ["key:S", "key:Down", "pad:DpadDown"],
          "left":  ["key:A", "key:Left", "pad:DpadLeft"],
          "right": ["key:D", "key:Right", "pad:DpadRight"],
          "stick": "pad:Left",
          "deadzone": 0.2
        }
      }
    })");
    return bindings;
}

void Input::setBindings(Bindings bindings) {
    bindings_ = std::move(bindings);
    actions_.assign(bindings_.actions.size(), {});
    axes_.assign(bindings_.axes.size(), {0.0f, 0.0f});
}

void Input::latch(Devices& devices, std::optional<glm::vec2> cursorGround) {
    cursorGround_.reset();
    for (std::size_t i = 0; i < bindings_.actions.size(); ++i) {
        ActionState& st = actions_[i];
        bool down = false;
        bool tapped = false;
        bool pointer = false;
        for (const Source& s : bindings_.actions[i].sources) {
            down = down || devices.down(s);
            tapped = tapped || devices.presses(s) > 0;
            if ((s.device == Device::Keyboard || s.device == Device::Mouse) && devices.presses(s))
                pointer = true;
        }
        const bool was = st.down;
        // A reset or rebind clears the action state, not the physical hold.
        // Only a new device edge can start a press, including a tap between steps.
        st.pressed = !was && tapped;
        st.released = (was && !down) || (!was && tapped && !down);
        st.down = down;
        st.pointer = st.pressed && pointer && cursorGround.has_value();
        if (st.pointer) cursorGround_ = cursorGround;
    }
    for (std::size_t i = 0; i < bindings_.axes.size(); ++i) {
        const AxisBinding& a = bindings_.axes[i];
        const auto any = [&devices](const std::vector<Source>& list) {
            for (const Source& s : list) {
                if (devices.down(s)) return true;
            }
            return false;
        };
        glm::vec2 v{0.0f, 0.0f};
        v.x = (any(a.right) ? 1.0f : 0.0f) - (any(a.left) ? 1.0f : 0.0f);
        v.y = (any(a.down) ? 1.0f : 0.0f) - (any(a.up) ? 1.0f : 0.0f);
        if (a.stickX && a.stickY) {
            const glm::vec2 stick{devices.axis(*a.stickX), devices.axis(*a.stickY)};
            const float len = std::sqrt(stick.x * stick.x + stick.y * stick.y);
            if (len > a.deadzone) {
                // Radial dead zone, rescaled so the live range starts at 0.
                const float scaled = std::min((len - a.deadzone) / (1.0f - a.deadzone), 1.0f);
                v += stick * (scaled / len);
            }
        }
        const float len = std::sqrt(v.x * v.x + v.y * v.y);
        if (len > 1.0f) v /= len; // diagonals and key + stick never exceed 1
        axes_[i] = v;
    }
    mouse_ = devices.mouse();
    lastPressed_ = devices.lastPressed();
    devices.clearEdges();
    ++steps_;
}

void Input::reset() {
    cursorGround_.reset();
    for (ActionState& st : actions_) st = {};
    for (glm::vec2& v : axes_) v = {0.0f, 0.0f};
}

void Input::replay(std::span<const std::string> actionNames, std::span<const std::string> axisNames,
                   const InputFrame& frame) {
    for (std::size_t i = 0; i < bindings_.actions.size(); ++i) {
        ActionState st{};
        for (std::size_t j = 0; j < actionNames.size() && j < frame.actions.size(); ++j) {
            if (actionNames[j] != bindings_.actions[i].name) continue;
            const std::uint8_t bits = frame.actions[j];
            st = {(bits & kDown) != 0, (bits & kPressed) != 0, (bits & kReleased) != 0,
                  (bits & kPointer) != 0};
        }
        actions_[i] = st;
    }
    for (std::size_t i = 0; i < bindings_.axes.size(); ++i) {
        glm::vec2 v{0.0f, 0.0f};
        for (std::size_t j = 0; j < axisNames.size() && j < frame.axes.size(); ++j) {
            if (axisNames[j] == bindings_.axes[i].name) v = frame.axes[j];
        }
        axes_[i] = v;
    }
    mouse_ = frame.mouse;
    cursorGround_ = frame.cursorGround;
    ++steps_;
}

InputFrame Input::capture(std::span<const std::string> actionNames,
                          std::span<const std::string> axisNames) const {
    InputFrame f;
    f.actions.reserve(actionNames.size());
    for (const std::string& name : actionNames) {
        const ActionState* st = find(name);
        std::uint8_t bits = 0;
        if (st != nullptr) {
            bits = static_cast<std::uint8_t>((st->down ? kDown : 0) | (st->pressed ? kPressed : 0) |
                                             (st->released ? kReleased : 0) |
                                             (st->pointer ? kPointer : 0));
        }
        f.actions.push_back(bits);
    }
    f.axes.reserve(axisNames.size());
    for (const std::string& name : axisNames) f.axes.push_back(axis(name));
    f.mouse = mouse_;
    f.cursorGround = cursorGround_;
    return f;
}

const Input::ActionState* Input::find(std::string_view action) const {
    for (std::size_t i = 0; i < bindings_.actions.size(); ++i) {
        if (bindings_.actions[i].name == action) return &actions_[i];
    }
    return nullptr;
}

std::optional<glm::vec2> Input::cursorGround(std::string_view action) const {
    const ActionState* st = find(action);
    return st && st->pointer && st->pressed ? cursorGround_ : std::nullopt;
}

bool Input::down(std::string_view action) const {
    const ActionState* st = find(action);
    return st != nullptr && st->down;
}

bool Input::pressed(std::string_view action) const {
    const ActionState* st = find(action);
    return st != nullptr && st->pressed;
}

bool Input::released(std::string_view action) const {
    const ActionState* st = find(action);
    return st != nullptr && st->released;
}

glm::vec2 Input::axis(std::string_view name) const {
    for (std::size_t i = 0; i < bindings_.axes.size(); ++i) {
        if (bindings_.axes[i].name == name) return axes_[i];
    }
    return {0.0f, 0.0f};
}

} // namespace obskur::input
