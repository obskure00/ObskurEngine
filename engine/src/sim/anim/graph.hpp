#pragma once

#include "sim/anim/animator.hpp"

#include <memory>
#include <optional>
#include <span>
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

struct AnimationState {
    std::string name;
    std::string clip;
    Direction fallback = Direction::S;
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

    template <class OnEvent>
    int step(Animator& a, const SpriteSheet& sheet, float dt, OnEvent&& onEvent) {
        if (!a.playing || dt <= 0 || a.speed <= 0) return currentFrame(a, sheet);
        const auto result = prepare(a, sheet);
        if (result == Playback::Unavailable) return -1;
        return detail::advanceResolved(a, sheet, dt, onEvent, result == Playback::Enter);
    }

private:
    struct Definition;
    explicit GraphPlayer(std::shared_ptr<const Definition> definition);
    std::shared_ptr<const Definition> definition_;
    std::size_t state_ = 0;
    std::optional<std::size_t> pending_;
    int ticks_ = 0;
    std::uint64_t entries_ = 0;

    bool consider(std::string_view signal);
    enum class Playback { Unavailable, Enter, Continue };
    Playback prepare(Animator& a, const SpriteSheet& sheet);
};

} // namespace obskur::anim
