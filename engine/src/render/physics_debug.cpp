#include "render/physics_debug.hpp"

#include "core/det_math.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace obskur::render {
namespace {

using Shape = physics::PhysicsWorld::DebugShape;

constexpr int kCircleSegments = 16;

std::string spanText(float bottom, float top, bool unbounded) {
    if (unbounded) return "z all";
    return std::format("z {:g}..{:g}", bottom, top);
}

// A footprint outline at height z, in order.
void outline(const Shape& s, float z, std::vector<glm::vec3>& pts) {
    pts.clear();
    if (s.footprint == physics::FootprintShape::Circle) {
        for (int i = 0; i < kCircleSegments; ++i) {
            const float a = det::kTwoPi * float(i) / float(kCircleSegments);
            const glm::vec2 d = det::direction(a);
            pts.push_back({s.centre + d * s.radius, z});
        }
        return;
    }
    const glm::vec2 h = s.halfExtents;
    for (const glm::vec2 c :
         {glm::vec2{-h.x, -h.y}, glm::vec2{h.x, -h.y}, glm::vec2{h.x, h.y}, glm::vec2{-h.x, h.y}}) {
        pts.push_back({s.centre + c, z});
    }
}

} // namespace

void buildPhysicsDebugDraw(std::span<const Shape> shapes, glm::vec2 zRange, PhysicsDebugDraw& out,
                           std::size_t maxWallLabels) {
    const std::size_t walls = static_cast<std::size_t>(std::count_if(
        shapes.begin(), shapes.end(), [](const Shape& s) { return s.kind == Shape::Kind::Wall; }));
    std::vector<glm::vec3> lo, hi;
    for (const Shape& s : shapes) {
        const bool unbounded = s.bottom <= zRange.x && s.top >= zRange.y;
        const float bottom = std::clamp(s.bottom, zRange.x, zRange.y);
        const float top = std::clamp(s.top, zRange.x, zRange.y);
        if (s.kind == Shape::Kind::Wall) {
            // The boundary is drawn one level high: its real top is out of sight.
            const float t = unbounded ? std::max(0.0f, bottom) + 16.0f : top;
            const float b = unbounded ? std::max(0.0f, bottom) : bottom;
            const DebugColour c = unbounded ? DebugColour::Boundary
                                  : s.ledge ? DebugColour::Ledge
                                            : DebugColour::Wall;
            const glm::vec3 a0{s.a, b}, b0{s.b, b}, a1{s.a, t}, b1{s.b, t};
            out.lines.push_back({a0, b0, c});
            out.lines.push_back({a1, b1, c});
            out.lines.push_back({a0, a1, c});
            out.lines.push_back({b0, b1, c});
            if (walls <= maxWallLabels) {
                out.labels.push_back(
                    {{(s.a + s.b) * 0.5f, t}, spanText(s.bottom, s.top, unbounded), c});
            }
            continue;
        }
        const DebugColour c = s.kind == Shape::Kind::Body ? DebugColour::Body
                              : s.active                  ? DebugColour::TriggerActive
                                                          : DebugColour::Trigger;
        outline(s, bottom, lo);
        outline(s, top, hi);
        for (std::size_t i = 0; i < lo.size(); ++i) {
            const std::size_t j = (i + 1) % lo.size();
            out.lines.push_back({lo[i], lo[j], c});
            out.lines.push_back({hi[i], hi[j], c});
        }
        // Verticals at the footprint's left- and rightmost points on screen (x − y extremes)
        // for circles, at every corner for boxes.
        if (s.footprint == physics::FootprintShape::Circle) {
            const glm::vec2 side = glm::vec2{1.0f, -1.0f} * (s.radius / std::sqrt(2.0f));
            for (const glm::vec2 p : {s.centre + side, s.centre - side}) {
                out.lines.push_back({{p, bottom}, {p, top}, c});
            }
        } else {
            for (std::size_t i = 0; i < lo.size(); ++i) out.lines.push_back({lo[i], hi[i], c});
        }
        out.labels.push_back({{s.centre, top}, spanText(s.bottom, s.top, false), c});
    }
}

void viewWorldBounds(glm::ivec2 origin, glm::ivec2 size, glm::vec2 zRange, glm::vec2& min,
                     glm::vec2& max) {
    // Projected (d, s) = (x − y, (x + y)/2 − z): x + y = 2(s + z), so over the view's rows and
    // the height range x + y spans [2(s0 + zMin), 2(s1 + zMax)] and x − y spans [d0, d1].
    const float d0 = float(origin.x), d1 = float(origin.x + size.x);
    const float s0 = float(origin.y), s1 = float(origin.y + size.y);
    const float sum0 = 2.0f * (s0 + zRange.x), sum1 = 2.0f * (s1 + zRange.y);
    min = {(sum0 + d0) * 0.5f, (sum0 - d1) * 0.5f};
    max = {(sum1 + d1) * 0.5f, (sum1 - d0) * 0.5f};
}

} // namespace obskur::render
