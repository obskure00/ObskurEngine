#pragma once

// The stock options screen (ARCHITECTURE.md §15.12, §16, roadmap M9.7), built with the widget
// toolkit: Sound (bus volumes), Video (scale mode, fullscreen, vsync) and Controls (rebinding
// with conflict detection) and Language (the string tables' locales, M11.4). Changes apply at once;
// closing the screen saves the settings and bindings to the preference path. Fully usable with a
// gamepad: the shoulder buttons switch tabs, the d-pad moves and changes sliders, South confirms,
// East closes.

#include "sim/input/rebind.hpp"
#include "ui/screen.hpp"

#include <string>
#include <utility>
#include <vector>

namespace obskur {

class Engine;

struct OptionsScreenDesc {
    // The rebindable slots and their labels, in order (input/rebind.hpp).
    // A label written @key is a string-table key (M11.4).
    std::vector<std::pair<std::string, std::string>> slots = {
        {"move.up", "@input.up"},     {"move.down", "@input.down"},
        {"move.left", "@input.left"}, {"move.right", "@input.right"},
        {"jump", "@input.jump"},      {"interact", "@input.interact"},
        {"attack", "@input.attack"},  {"dodge", "@input.dodge"},
        {"pause", "@input.pause"},    {"quick1", "@input.quick1"},
        {"quick2", "@input.quick2"}};
    std::function<void()> onClose;
};

// A control as the options screen shows it ("Space", "South", "LeftX+").
std::string controlLabel(const input::Source& s);

// Pushes the options screen onto the engine's UI stack and returns it.
ui::Screen& pushOptionsScreen(Engine& engine, OptionsScreenDesc desc = {});

} // namespace obskur
