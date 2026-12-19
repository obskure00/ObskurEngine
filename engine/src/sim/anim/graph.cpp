#include "sim/anim/graph.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace obskur::anim {

std::vector<TimelineFrame> timeline(const SpriteSheet& sheet, int clipIndex) {
    if (clipIndex < 0 || static_cast<std::size_t>(clipIndex) >= sheet.clips.size()) return {};
    const auto& clip = sheet.clips[static_cast<std::size_t>(clipIndex)];
    std::vector<TimelineFrame> frames;
    std::int64_t start = 0;
    for (const int index : clip.sequence) {
        if (index < 0 || static_cast<std::size_t>(index) >= sheet.frames.size()) return {};
        const int ms = sheet.frames[static_cast<std::size_t>(index)].durationMs;
        if (ms <= 0) return {};
        TimelineFrame frame{index, start, ms, {}};
        for (const auto& event : clip.events)
            if (event.frame == index - clip.from) frame.events.push_back(event.name);
        frames.push_back(std::move(frame));
        start += ms;
    }
    return frames;
}

namespace {
ClipRef resolveState(const AnimationState& state, const SpriteSheet& sheet, Direction facing) {
    if (static_cast<std::size_t>(facing) >= kDirectionCount) return {};
    auto ref = sheet.findClip(state.clip, facing);
    if (ref.clip < 0) ref = sheet.findClip(state.clip, state.fallback);
    return ref;
}

// Changing facing must never move a committed marker or restart the clock.
// Check the current asset too, since an artist can reload it during play.
struct Timing {
    int repeat;
    std::vector<TimelineFrame> frames;

    bool matches(const SpriteSheet& sheet, int clipIndex) const {
        if (clipIndex < 0) return false;
        const auto& clip = sheet.clips[static_cast<std::size_t>(clipIndex)];
        if (repeat != clip.repeat || frames.size() != clip.sequence.size()) return false;
        for (std::size_t i = 0; i < frames.size(); ++i) {
            const int index = clip.sequence[i];
            if (index < 0 || static_cast<std::size_t>(index) >= sheet.frames.size() ||
                sheet.frames[static_cast<std::size_t>(index)].durationMs != frames[i].durationMs)
                return false;
            const auto& names = frames[i].events;
            std::size_t n = 0;
            for (const auto& event : clip.events) {
                if (event.frame != index - clip.from) continue;
                if (n == names.size() || names[n++] != event.name) return false;
            }
            if (n != names.size()) return false;
        }
        return true;
    }
};
} // namespace

struct GraphPlayer::Definition {
    std::vector<AnimationState> states;
    std::vector<Timing> timings;
    std::vector<Transition> edges;
    std::vector<std::size_t> destinations;
};

GraphPlayer::GraphPlayer(std::shared_ptr<const Definition> definition)
    : definition_(std::move(definition)) {}

std::optional<GraphPlayer> GraphPlayer::create(const SpriteSheet& sheet,
                                               std::vector<AnimationState> states,
                                               std::vector<Transition> transitions,
                                               std::string& error) {
    error.clear();
    auto graph = std::make_shared<Definition>();
    const auto indexOf = [&](std::string_view name) {
        const auto it = std::ranges::find(graph->states, name, &AnimationState::name);
        return static_cast<std::size_t>(it - graph->states.begin());
    };
    if (states.empty()) {
        error = "An animation graph needs an initial state";
        return std::nullopt;
    }
    for (auto& s : states) {
        if (s.name.empty() || indexOf(s.name) != graph->states.size()) {
            error = "Empty or duplicate animation state '" + s.name + "'";
            return std::nullopt;
        }
        const int first = resolveState(s, sheet, s.fallback).clip;
        auto frames = timeline(sheet, first);
        if (s.clip.empty() || frames.empty()) {
            error = s.name + " cannot resolve fallback for '" + s.clip + "'";
            return std::nullopt;
        }
        Timing timing{sheet.clips[static_cast<std::size_t>(first)].repeat, std::move(frames)};
        for (std::size_t i = 0; i < kDirectionCount; ++i) {
            const auto dir = static_cast<Direction>(i);
            if (!timing.matches(sheet, resolveState(s, sheet, dir).clip)) {
                error = s.name + " has incompatible timing or events facing " +
                        std::string(directionSuffix(dir));
                return std::nullopt;
            }
        }
        graph->states.push_back(std::move(s));
        graph->timings.push_back(std::move(timing));
    }
    for (const auto& edge : transitions) {
        const auto from = indexOf(edge.from);
        const auto to = indexOf(edge.to);
        if (from == states.size() || to == states.size()) {
            error = "Unknown state on transition " + edge.from + " -> " + edge.to;
            return std::nullopt;
        }
        if (edge.begin < 0 || (edge.end && *edge.end <= edge.begin)) {
            error = edge.from + " has an empty or negative interruption window";
            return std::nullopt;
        }
        if (edge.signal.empty() && graph->timings[from].repeat == 0) {
            error = edge.from + " loops forever and cannot complete";
            return std::nullopt;
        }
        graph->destinations.push_back(to);
    }
    graph->edges = std::move(transitions);
    return GraphPlayer{std::move(graph)};
}

const AnimationState& GraphPlayer::state() const {
    return definition_->states[state_];
}
std::span<const Transition> GraphPlayer::transitions() const {
    return definition_->edges;
}

bool GraphPlayer::consider(std::string_view signal) {
    const auto& edges = definition_->edges;
    bool accepted = false;
    for (std::size_t i = 0; i < edges.size(); ++i) {
        const auto& edge = edges[i];
        if (edge.from != state().name || edge.signal != signal || ticks_ < edge.begin ||
            (edge.end && ticks_ >= *edge.end))
            continue;
        accepted = true;
        if (!pending_ || edge.priority > edges[*pending_].priority ||
            (edge.priority == edges[*pending_].priority && i < *pending_))
            pending_ = i;
    }
    return accepted;
}

bool GraphPlayer::request(std::string_view signal) {
    return !signal.empty() && consider(signal);
}

GraphPlayer::Playback GraphPlayer::prepare(Animator& a, const SpriteSheet& sheet) {
    if (ticks_ > 0 && a.finished) consider({});
    const auto next = pending_ ? definition_->destinations[*pending_] : state_;
    const auto& target = definition_->states[next];
    const auto ref = resolveState(target, sheet, a.direction);
    if (!definition_->timings[next].matches(sheet, ref.clip)) return Playback::Unavailable;
    const bool restart = ticks_ == 0 || pending_.has_value();
    if (!restart && (a.position < 0 || static_cast<std::size_t>(a.position) >=
                                           definition_->timings[next].frames.size()))
        return Playback::Unavailable;
    if (restart) {
        ++entries_;
        state_ = next;
        pending_.reset();
        ticks_ = 0;
        a.position = a.cycles = 0;
        a.elapsedUs = 0;
        a.finished = false;
    }
    a.clip = target.clip;
    a.clipIndex = ref.clip;
    a.flip = ref.flip;
    if (ticks_ < std::numeric_limits<int>::max()) ++ticks_;
    return restart ? Playback::Enter : Playback::Continue;
}

} // namespace obskur::anim
