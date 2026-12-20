#pragma once
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::rpg {
enum class Track { Camera, Move, Animation, Speech, Fade, Music, Ambience, Sound, Talk, Reward };
inline constexpr std::array<std::string_view, 10> trackNames{
    "camera", "move",     "animation", "speech", "fade",
    "music",  "ambience", "sound",     "talk",   "reward"};
inline constexpr int maxTimelineTicks = 36000;
struct Cue {
    Track track = Track::Camera;
    int at = 0, duration = 60;
    std::string actor{}, value{}, grant{};
    int x = 0, y = 0, speed = 48, amount = 1;
    bool operator==(const Cue&) const = default;
};
using Timeline = std::vector<Cue>;
struct TimelineEvent {
    int tick;
    std::size_t cue;
    bool start;
};
struct TimelinePlan {
    std::vector<TimelineEvent> events;
    std::string error;
    explicit operator bool() const { return error.empty(); }
};
bool timelineId(std::string_view name);
std::string timelinePath(std::string_view id);
TimelinePlan compileTimeline(const Timeline& cues);
std::optional<Timeline> parseTimeline(std::string_view source, std::string& error);
std::optional<std::string> serializeTimeline(const Timeline& cues);
} // namespace obskur::rpg
