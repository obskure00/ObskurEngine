#include "sim/scene/zones.hpp"

#include <glm/geometric.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace obskur::scene {
namespace {

using json = nlohmann::json;

bool inside(std::span<const glm::vec2> poly, glm::vec2 p) {
    bool in = false;
    for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const glm::vec2 a = poly[i];
        const glm::vec2 b = poly[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) {
            in = !in;
        }
    }
    return in;
}

float edgeDistance(std::span<const glm::vec2> poly, glm::vec2 p) {
    float best = std::numeric_limits<float>::max();
    for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const glm::vec2 a = poly[j];
        const glm::vec2 ab = poly[i] - a;
        const float len2 = glm::dot(ab, ab);
        const float t = len2 > 0.0f ? std::clamp(glm::dot(p - a, ab) / len2, 0.0f, 1.0f) : 0.0f;
        best = std::min(best, glm::distance(p, a + ab * t));
    }
    return best;
}

} // namespace

float zoneWeight(const Zone& zone, glm::vec2 p) {
    if (zone.polygon.size() < 3 || !inside(zone.polygon, p)) return 0.0f;
    if (zone.fade <= 0.0f) return 1.0f;
    const float t = std::clamp(edgeDistance(zone.polygon, p) / zone.fade, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

std::vector<MixEntry> zonedMix(const Environment& base, std::span<const Zone> zones, glm::vec2 p,
                               std::string_view field) {
    const auto baseValue = [&]() -> std::string {
        if (field == "ambience") return base.ambience;
        if (field == "music") return base.music;
        if (field == "gradeLut") return base.gradeLut;
        if (field == "gradeLutB") return base.gradeLutB;
        return {};
    };
    std::vector<MixEntry> mix{{baseValue(), 1.0f}};
    std::vector<std::size_t> order(zones.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return zones[a].priority < zones[b].priority;
    });
    for (const std::size_t i : order) {
        const float w = zoneWeight(zones[i], p);
        if (w <= 0.0f) continue;
        const json overrides = json::parse(zones[i].environment, nullptr, false);
        if (!overrides.is_object()) continue;
        const auto it = overrides.find(std::string(field));
        if (it == overrides.end() || !it->is_string()) continue;
        for (MixEntry& m : mix) m.weight *= 1.0f - w;
        const std::string value = it->get<std::string>();
        auto same = std::find_if(mix.begin(), mix.end(),
                                 [&](const MixEntry& m) { return m.value == value; });
        if (same == mix.end()) {
            mix.push_back({value, w});
        } else {
            same->weight += w;
        }
    }
    std::erase_if(mix, [](const MixEntry& m) { return m.weight <= 0.0f; });
    return mix;
}

Environment zonedEnvironment(const Environment& base, std::span<const Zone> zones, glm::vec2 p) {
    std::vector<std::size_t> order(zones.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return zones[a].priority < zones[b].priority;
    });
    Environment env = base;
    for (const std::size_t i : order) {
        const float w = zoneWeight(zones[i], p);
        if (w <= 0.0f) continue;
        const auto target = environmentFromJson(zones[i].environment, nullptr, &env);
        if (!target) continue;
        env = blendEnvironment(env, *target, w);
    }
    return env;
}

} // namespace obskur::scene
