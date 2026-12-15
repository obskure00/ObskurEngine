#include "sim/scene/zones.hpp"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace obskur::scene {
namespace {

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
