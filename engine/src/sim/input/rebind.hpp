#pragma once

// Rebinding with conflict detection (ARCHITECTURE.md §7.6, roadmap M9.7). A slot is an action
// ("jump") or one direction of an axis ("move.up"). Each slot keeps one control per kind, the
// keyboard and mouse kind and the gamepad kind, so a player rebinding a key never loses the
// gamepad button and the other way round. Conflicts are checked among a list of slots (the ones
// the options screen offers; menu actions such as confirm are fixed and share controls freely).

#include "sim/input/actions.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::input {

enum class ControlKind { KeyboardMouse, Gamepad };
ControlKind kindOf(const Source& s);

// The controls of a slot, or null for an unknown slot.
std::vector<Source>* slotSources(Bindings& b, std::string_view slot);
const std::vector<Source>* slotSources(const Bindings& b, std::string_view slot);

// The slot's control of a kind, or nullopt.
std::optional<Source> slotControl(const Bindings& b, std::string_view slot, ControlKind kind);

// The slots among `among` (other than `except`) that use s.
std::vector<std::string> conflicts(const Bindings& b, const Source& s,
                                   std::span<const std::string> among, std::string_view except);

enum class RebindResult {
    Bound,    // the slot now uses the control
    Swapped,  // another slot used it and got the slot's old control of that kind
    Rejected, // unknown slot, disallowed conflict or control without a binding name
};
struct Rebind {
    RebindResult result = RebindResult::Rejected;
    std::string other; // first conflict on swap or conflict rejection, otherwise empty
};

// Gives `slot` the control s in place of its control of the same kind. A slot among `among`
// that already uses s gets the old control when swap is true (or loses s when the slot had
// none of that kind); with swap false the rebind is rejected. Any control assigned by this
// operation must round-trip through the binding file. Rejection leaves all slots unchanged.
Rebind rebind(Bindings& b, std::string_view slot, const Source& s,
              std::span<const std::string> among, bool swap = true);

} // namespace obskur::input
