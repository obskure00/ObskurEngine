#pragma once

// Input recording and replay (ARCHITECTURE.md §18.2 "Replays"; roadmap M3.9). A recording holds
// the latched input of every fixed step: each action's down/pressed/released bits, each axis and
// the mouse. Replaying feeds those frames to Input instead of latching the devices, so the same
// steps see the same input and a deterministic simulation reaches the same state. Recording the
// latched actions rather than raw device events keeps a replay valid when bindings change.

#include "sim/input/actions.hpp"

#include <glm/vec2.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::input {

class InputRecording {
public:
    InputRecording() = default;
    // An empty recording of the actions and axes these bindings name.
    explicit InputRecording(const Bindings& bindings);

    const std::vector<std::string>& actionNames() const { return actions_; }
    const std::vector<std::string>& axisNames() const { return axes_; }
    std::size_t size() const { return frames_.size(); }
    bool empty() const { return frames_.empty(); }
    const InputFrame& frame(std::size_t step) const { return frames_[step]; }
    void append(InputFrame frame) { frames_.push_back(std::move(frame)); }

    // JSON: {"format": "obskur-input", "version": 1, "actions": [...], "axes": [...],
    // "frames": [{"n": repeat, "a": [bits...], "x": [[x, y]...], "m": [x, y]}...]}. Runs of equal
    // frames are stored once with their count. Floats round-trip exactly.
    std::string toJson() const;
    static std::optional<InputRecording> fromJson(std::string_view text, std::string* error);
    bool save(const std::filesystem::path& path) const;
    static std::optional<InputRecording> load(const std::filesystem::path& path,
                                              std::string* error);

    bool operator==(const InputRecording&) const = default;

private:
    std::vector<std::string> actions_;
    std::vector<std::string> axes_;
    std::vector<InputFrame> frames_;
};

} // namespace obskur::input
