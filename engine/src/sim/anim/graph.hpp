#pragma once

#include "sim/anim/animator.hpp"

#include <glm/vec2.hpp>

#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace obskur::anim {

// One cycle in playback order, including repeated visits on ping-pong clips.
struct TimelineFrame {
    int frame = 0;
    std::int64_t startMs = 0;
    int durationMs = 0;
    std::vector<std::string> events;
};
std::vector<TimelineFrame> timeline(const SpriteSheet& sheet, int clipIndex);

// Zero-based advancing steps. Optional travel is in world units along the
// requested screen facing. An explicit zero holds position for one physics step.
struct TickMarker {
    int tick = 0;
    std::string event;
    std::optional<float> forward = std::nullopt;
};

struct AnimationState {
    std::string name;
    std::string clip;
    Direction fallback = Direction::S;
    std::vector<TickMarker> markers{};
    int period = 0; // zero plays the markers once per state entry
};

struct Transition {
    std::string from;
    std::string to;
    std::string signal; // empty = on completion of a finite clip
    int priority = 0;
    int begin = 0; // inclusive, in completed animation steps since entry
    std::optional<int> end = std::nullopt; // exclusive
};

// Copy a fresh player to share the validated definition among actors. Each copy owns
// its cursor and pending input. The ordinary Animator stores the frame clock as usual.
class GraphPlayer {
public:
    static std::optional<GraphPlayer> create(const SpriteSheet& sheet,
                                             std::vector<AnimationState> states,
                                             std::vector<Transition> transitions,
                                             std::string& error);

    const AnimationState& state() const;
    int ticks() const { return ticks_; }
    // Counts state entries, including explicit self-transitions. Consumers can
    // expire effects opened by an earlier state without inventing frame events.
    std::uint64_t entries() const { return entries_; }
    std::span<const Transition> transitions() const;

    // Returns whether any open edge accepts the signal. Highest priority wins,
    // with declaration order breaking ties independently of submission order.
    bool request(std::string_view signal);
    // Keep one early input for up to this many advancing steps of this state.
    bool buffer(std::string_view signal, int steps);
    std::optional<glm::vec2> takeMotion() { return std::exchange(motion_, std::nullopt); }
    int markerTick() const; // -1 before the first step

    template <class OnEvent>
    int step(Animator& a, const SpriteSheet& sheet, float dt, OnEvent&& onEvent) {
        if (!a.playing || dt <= 0 || a.speed <= 0) return currentFrame(a, sheet);
        const auto result = prepare(a, sheet);
        if (result == Playback::Unavailable) return -1;
        const int frame = detail::advanceResolved(a, sheet, dt, onEvent, result == Playback::Enter);
        const auto& clip = sheet.clips[static_cast<std::size_t>(a.clipIndex)];
        for (const auto& marker : activeMarkers()) {
            if (marker.forward) motion_ = displacement(a.direction, *marker.forward);
            if (!marker.event.empty())
                onEvent(FrameEvent{frame - clip.from, marker.event}, a.clipIndex);
        }
        return frame;
    }

private:
    struct Definition;
    explicit GraphPlayer(std::shared_ptr<const Definition> definition);
    std::shared_ptr<const Definition> definition_;
    std::size_t state_ = 0;
    std::optional<std::size_t> pending_;
    int ticks_ = 0;
    std::uint64_t entries_ = 0;

    std::string buffered_;
    int remaining_ = 0;
    std::optional<glm::vec2> motion_;

    std::span<const TickMarker> activeMarkers() const;
    static glm::vec2 displacement(Direction direction, float forward);
    bool consider(std::string_view signal);
    enum class Playback { Unavailable, Enter, Continue };
    Playback prepare(Animator& a, const SpriteSheet& sheet);
};

} // namespace obskur::anim
