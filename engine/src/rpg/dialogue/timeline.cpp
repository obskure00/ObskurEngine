#include "rpg/dialogue/timeline.hpp"
#include "sim/assets/vfs.hpp"
#include <algorithm>
#include <format>
#include <nlohmann/json.hpp>
#include <set>
#include <tuple>

namespace obskur::rpg {
namespace {
using Json = nlohmann::json;
constexpr std::size_t maxCues = 128, maxBytes = 256 * 1024;
bool valid(std::string_view text) {
    return text.size() <= 1024 && text.find('\0') == std::string_view::npos;
}
bool audio(Track t) {
    return t == Track::Music || t == Track::Ambience || t == Track::Sound;
}
bool bounded(const Json& number) {
    if (number.is_number_unsigned()) return number.get<std::uint64_t>() <= 1000000;
    return number.is_number_integer() && number >= -1000000 && number <= 1000000;
}
} // namespace
bool timelineId(std::string_view name) {
    return !name.empty() && name.size() <= 64 &&
           name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") ==
               std::string_view::npos;
}
std::string timelinePath(std::string_view id) {
    return timelineId(id) ? std::format("timeline-{}.json", id) : std::string{};
}
TimelinePlan compileTimeline(const Timeline& cues) {
    TimelinePlan result;
    if (cues.empty() || cues.size() > maxCues) return {{}, "Expected 1 to 128 cues"};
    std::set<std::string> grants;
    for (std::size_t i = 0; i < cues.size(); ++i) {
        const auto& c = cues[i];
        auto issue = [&](std::string_view why) -> TimelinePlan {
            return {{}, std::format("Cue {}: {}", i + 1, why)};
        };
        auto t = c.track;
        if (std::size_t(t) >= trackNames.size()) return issue("Unknown track");
        const bool point = t == Track::Reward || t == Track::Talk;
        if (c.at < 0 || c.at > maxTimelineTicks || c.duration < 0 ||
            c.duration > maxTimelineTicks - c.at || point != (c.duration == 0))
            return issue("Invalid start or duration");
        if (!valid(c.value) || !valid(c.actor) || !valid(c.grant) || c.x < -1000000 ||
            c.x > 1000000 || c.y < -1000000 || c.y > 1000000 || c.speed < 1 || c.speed > 10000 ||
            c.amount < 1 || c.amount > 1000000)
            return issue("Field outside supported range");
        if ((t == Track::Move || t == Track::Animation || t == Track::Talk) && c.actor.empty())
            return issue("Name an actor");
        if ((t == Track::Speech || t == Track::Animation) && c.value.empty())
            return issue("Missing text or clip");
        if (t == Track::Fade && c.value != "in" && c.value != "out") return issue("Use in or out");
        if (audio(t) && (c.value.empty() || assets::normalizePath(c.value) != c.value))
            return issue("Invalid audio path");
        if (t == Track::Reward && (!timelineId(c.grant) || !grants.insert(c.grant).second ||
                                   c.value.empty() || c.value.starts_with("timeline.")))
            return issue("Use a unique grant ID and a world counter outside timeline.*");
        result.events.push_back({c.at, i, true});
        if (!point) result.events.push_back({c.at + c.duration, i, false});
    }
    // Finish old clips before starting new ones. At a shared tick, source
    // order places an irreversible action before or after a dialogue barrier.
    std::ranges::sort(result.events, {},
                      [](const TimelineEvent& e) { return std::tuple(e.tick, e.start, e.cue); });
    std::array<int, trackNames.size()> ends{};
    for (auto e : result.events) {
        if (!e.start) continue;
        const auto& c = cues[e.cue];
        // Talk suspends the clock until Ink returns. Keep timed visual
        // tracks clear of that boundary, including events on the same tick.
        if (c.track == Track::Talk) {
            for (auto lane :
                 {Track::Move, Track::Animation, Track::Speech, Track::Fade, Track::Camera})
                if (ends[std::size_t(lane)] > c.at) return {{}, "End visual cues before dialogue"};
        }
        auto& end = ends[std::size_t(c.track)];
        if (c.at < end)
            return {{},
                    std::format("Cue {} overlaps another {} cue", e.cue + 1,
                                trackNames[std::size_t(c.track)])};
        end = c.at + c.duration;
    }
    return result;
}

std::optional<Timeline> parseTimeline(std::string_view source, std::string& error) {
    error.clear();
    auto fail = [&](std::string why) -> std::optional<Timeline> {
        error = std::move(why);
        return {};
    };
    if (source.size() > maxBytes) return fail("Timeline exceeds 256 KiB");
    auto doc = Json::parse(source, nullptr, false);
    if (!doc.is_object() || doc.size() != 2 || !doc.contains("version") ||
        !bounded(doc["version"]) || doc["version"] != 1 || !doc.contains("cues") ||
        !doc["cues"].is_array() || doc["cues"].size() > maxCues)
        return fail("Expected version 1 and a cues array");
    Timeline cues;
    for (auto& row : doc["cues"]) {
        if (!row.is_object() || !row.contains("track") || !row.contains("at") ||
            !row.contains("duration"))
            return fail("Each cue needs track, at and duration");
        Cue c;
        for (auto& [key, v] : row.items()) {
            if (key == "track" && v.is_string()) {
                auto pos = std::ranges::find(trackNames, v.get<std::string>());
                if (pos == trackNames.end()) return fail("Unknown track");
                c.track = Track(pos - trackNames.begin());
            } else if (key == "actor" && v.is_string())
                c.actor = v.get<std::string>();
            else if (key == "value" && v.is_string())
                c.value = v.get<std::string>();
            else if (key == "grant" && v.is_string())
                c.grant = v.get<std::string>();
            else if (key == "at" && bounded(v))
                c.at = v.get<int>();
            else if (key == "duration" && bounded(v))
                c.duration = v.get<int>();
            else if (key == "x" && bounded(v))
                c.x = v.get<int>();
            else if (key == "y" && bounded(v))
                c.y = v.get<int>();
            else if (key == "speed" && bounded(v))
                c.speed = v.get<int>();
            else if (key == "amount" && bounded(v))
                c.amount = v.get<int>();
            else
                return fail("Unexpected field or type for " + key);
        }
        cues.push_back(std::move(c));
    }
    auto plan = compileTimeline(cues);
    if (!plan) return fail(plan.error);
    return cues;
}
std::optional<std::string> serializeTimeline(const Timeline& cues) {
    if (!compileTimeline(cues)) return {};
    Json rows = Json::array();
    for (const auto& c : cues) {
        Json row = {
            {"track", trackNames[std::size_t(c.track)]}, {"at", c.at}, {"duration", c.duration}};
        if (!c.actor.empty()) row["actor"] = c.actor;
        if (!c.value.empty()) row["value"] = c.value;
        if (!c.grant.empty()) row["grant"] = c.grant;
        if (c.x) row["x"] = c.x;
        if (c.y) row["y"] = c.y;
        if (c.speed != 48) row["speed"] = c.speed;
        if (c.amount != 1) row["amount"] = c.amount;
        rows.push_back(std::move(row));
    }
    try {
        auto bytes = Json{{"version", 1}, {"cues", rows}}.dump(2) + "\n";
        if (bytes.size() <= maxBytes) return bytes;
    } catch (const Json::type_error&) { /* invalid UTF-8 */
    }
    return {};
}
} // namespace obskur::rpg
