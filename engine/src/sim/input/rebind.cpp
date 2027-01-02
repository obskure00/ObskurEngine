#include "sim/input/rebind.hpp"

#include <algorithm>

namespace obskur::input {
namespace {

template <class B>
auto* findSlot(B& b, std::string_view slot) {
    using List =
        std::conditional_t<std::is_const_v<B>, const std::vector<Source>, std::vector<Source>>;
    List* none = nullptr;
    const std::size_t dot = slot.find('.');
    if (dot == std::string_view::npos) {
        for (auto& a : b.actions) {
            if (a.name == slot) return &a.sources;
        }
        return none;
    }
    const std::string_view axis = slot.substr(0, dot);
    const std::string_view dir = slot.substr(dot + 1);
    for (auto& a : b.axes) {
        if (a.name != axis) continue;
        if (dir == "up") return &a.up;
        if (dir == "down") return &a.down;
        if (dir == "left") return &a.left;
        if (dir == "right") return &a.right;
    }
    return none;
}

} // namespace

ControlKind kindOf(const Source& s) {
    return s.device == Device::Gamepad || s.device == Device::GamepadAxis
               ? ControlKind::Gamepad
               : ControlKind::KeyboardMouse;
}

std::vector<Source>* slotSources(Bindings& b, std::string_view slot) {
    return findSlot(b, slot);
}

const std::vector<Source>* slotSources(const Bindings& b, std::string_view slot) {
    return findSlot(b, slot);
}

std::optional<Source> slotControl(const Bindings& b, std::string_view slot, ControlKind kind) {
    const auto* list = slotSources(b, slot);
    if (list == nullptr) return std::nullopt;
    for (const Source& s : *list) {
        if (kindOf(s) == kind) return s;
    }
    return std::nullopt;
}

std::vector<std::string> conflicts(const Bindings& b, const Source& s,
                                   std::span<const std::string> among, std::string_view except) {
    std::vector<std::string> out;
    for (const std::string& slot : among) {
        if (slot == except) continue;
        const auto* list = slotSources(b, slot);
        if (list != nullptr && std::find(list->begin(), list->end(), s) != list->end()) {
            out.push_back(slot);
        }
    }
    return out;
}

Rebind rebind(Bindings& b, std::string_view slot, const Source& s,
              std::span<const std::string> among, bool swap) {
    std::vector<Source>* list = slotSources(b, slot);
    if (list == nullptr || parseSource(sourceName(s)) != s) return {};
    const auto clash = conflicts(b, s, among, slot);
    if (!clash.empty() && !swap) return {.result = RebindResult::Rejected, .other = clash.front()};

    // The slot's first control of this kind is replaced; any others of the kind go, so the
    // slot keeps exactly one per kind.
    const ControlKind kind = kindOf(s);
    std::optional<Source> old;
    std::vector<Source> kept;
    for (const Source& c : *list) {
        if (kindOf(c) == kind) {
            if (!old) old = c;
        } else {
            kept.push_back(c);
        }
    }
    // Validate the outgoing control too, before either side of a swap changes.
    if (!clash.empty() && old && parseSource(sourceName(*old)) != *old) return {};
    kept.push_back(s);
    *list = std::move(kept);
    if (clash.empty()) return {.result = RebindResult::Bound, .other = {}};

    for (const std::string& other : clash) {
        std::vector<Source>* theirs = slotSources(b, other);
        for (Source& c : *theirs) {
            if (c == s) c = old.value_or(Source{});
        }
        if (!old) std::erase(*theirs, Source{});
    }
    return {.result = RebindResult::Swapped, .other = clash.front()};
}

} // namespace obskur::input
