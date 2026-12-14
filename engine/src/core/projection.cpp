#include "core/projection.hpp"

#include <cmath>

namespace obskur {

std::optional<NearnessPlane> planeThrough(glm::vec3 p0, glm::vec3 p1, glm::vec3 p2) {
    // Solve a·sx + b·sy + c = n at the three projected points. Differences remove c; Cramer's
    // rule on the 2×2 system in double keeps world-scale coordinates exact enough.
    const glm::dvec2 s0 = project(p0);
    const glm::dvec2 e1 = glm::dvec2(project(p1)) - s0;
    const glm::dvec2 e2 = glm::dvec2(project(p2)) - s0;
    const double n0 = nearness(p0);
    const double dn1 = double(nearness(p1)) - n0;
    const double dn2 = double(nearness(p2)) - n0;

    const double det = e1.x * e2.y - e1.y * e2.x;
    // Collinear projections: relative to the size of the triangle on screen.
    const double scale = (std::abs(e1.x) + std::abs(e1.y)) * (std::abs(e2.x) + std::abs(e2.y));
    if (scale == 0.0 || std::abs(det) <= 1e-9 * scale) return std::nullopt;

    const double a = (dn1 * e2.y - dn2 * e1.y) / det;
    const double b = (e1.x * dn2 - e2.x * dn1) / det;
    const double c = n0 - a * s0.x - b * s0.y;
    return NearnessPlane{float(a), float(b), float(c)};
}

glm::ivec2 snapToPixel(glm::vec3 world) {
    // Each screen coordinate is formed once, in double, then rounded: never from rounded x, y, z.
    const double x = world.x, y = world.y, z = world.z;
    const double sx = x - y;
    const double sy = (x + y) * 0.5 - z;
    return {int(std::floor(sx + 0.5)), int(std::floor(sy + 0.5))};
}

NearnessPlane billboardPlaneAtFoot(glm::vec3 foot) {
    // n(sb) = 2·sb + 3·z at the snapped foot row, falling by one per row upward.
    const float sb = float(snapToPixel(foot).y);
    return {0.0f, -1.0f, 3.0f * (sb + foot.z)};
}

DepthRange depthRange(float originY, int height, float zMin, float zMax, float pad) {
    return {2.0f * originY + 3.0f * zMin - pad,
            2.0f * (originY + float(height)) + 3.0f * zMax + pad};
}

glm::vec3 reconstructWorld(glm::ivec2 pixel, float depth, glm::vec2 origin, DepthRange range) {
    const glm::vec2 s = origin + glm::vec2(pixel) + 0.5f;
    return worldFromNearness(s, nearnessFromDepth(depth, range));
}

} // namespace obskur
