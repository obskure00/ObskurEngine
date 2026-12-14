#pragma once

// Space, projection and depth (ARCHITECTURE.md §4.2–4.4, §4.7, roadmap M2.1). Pure functions
// with no GL, so the headless unit tests cover them; core/projection_glsl.hpp holds the matching
// GLSL include, which the render tests check against these functions on a real GPU.
//
// Conventions (§4.1): 1 world unit = 1 art pixel; +x east (screen right), +y south (toward the
// viewer, screen down), +z up. An entity's position is its foot point.
//
// Two kinds of screen coordinates appear here:
// - projected world coordinates s = (sx, sy) = (x, y − z): where a world point lands on an
//   infinite screen whose origin is the world origin. They do not depend on the camera, so
//   nearness planes are stored in them and static geometry (per-chunk buffers, §10.4) never
//   changes when the camera moves.
// - framebuffer pixels (col, row): row 0 at the top. A framebuffer whose top-left pixel shows
//   projected point `origin` (CameraView::origin) puts s at pixel s − origin, and the centre of
//   pixel (col, row) is s = origin + (col + 0.5, row + 0.5).

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <optional>

namespace obskur {

// Oblique projection (§4.2): sx = x, sy = y − z. Every point on the view ray (x, y + t, z + t)
// lands on the same s; larger t is closer to the camera.
inline glm::vec2 project(glm::vec3 world) {
    return {world.x, world.y - world.z};
}

// Nearness (§4.3): distance along the view ray up to a constant scale, larger = closer.
constexpr float nearness(glm::vec3 world) {
    return world.y + world.z;
}

// A nearness plane n(sx, sy) = a·sx + b·sy + c over projected world coordinates (§4.3). Every
// render quad carries one; the vertex shader evaluates it at the corners and interpolation makes
// it exact at every pixel.
struct NearnessPlane {
    float a = 0.0f;
    float b = 0.0f;
    float c = 0.0f;

    constexpr float at(glm::vec2 s) const { return a * s.x + b * s.y + c; }
    // The same plane raised by bias nearness units (ε for uprights, depthBias, §4.6–4.7).
    constexpr NearnessPlane biased(float bias) const { return {a, b, c + bias}; }
    constexpr bool operator==(const NearnessPlane&) const = default;
};

// A flat (horizontal) surface at height z0: floors, cliff tops, rugs, water. n = sy + 2·z0.
constexpr NearnessPlane flatPlane(float z0) {
    return {0.0f, 1.0f, 2.0f * z0};
}

// An upright surface facing the camera at base y0: characters, walls, cliff faces, trees.
// n = 2·y0 − sy, whatever the height of the surface's foot.
constexpr NearnessPlane uprightPlane(float y0) {
    return {0.0f, -1.0f, 2.0f * y0};
}

// The plane through three world points (§4.3, "any plane": ramps, stairs, slanted roofs), or
// nothing when their projections are collinear: a surface seen edge-on (facing ±x, or containing
// the view ray) covers no pixels and needs no plane.
std::optional<NearnessPlane> planeThrough(glm::vec3 p0, glm::vec3 p1, glm::vec3 p2);

// Snapping (§4.7): extraction rounds x and the single quantity y − z to whole pixels, half up
// (floor(v + 0.5), as the pixel camera does). y and z are never rounded separately, which would
// round twice. The result is the projected pixel of the point.
glm::ivec2 snapToPixel(glm::vec3 world);

// The upright plane of a sprite whose foot is at `foot`, built from the snapped base row so that
// depth agrees with the pixels drawn (§4.7). At the base row it ties with the flat plane at the
// foot's height, n = sb + 2·z, which ε then breaks in the upright's favour.
NearnessPlane uprightPlaneAtFoot(glm::vec3 foot);

// Foot-tie bias for uprights (§4.7): uprights win where they meet the floor they stand on.
inline constexpr float kUprightBias = 0.5f;

// Nearness units added above and below the visible range by depthRange (§4.3), so biased quads
// (ε, depthBias) at the edges stay inside [0, 1].
inline constexpr float kDepthPad = 16.0f;

// The nearness range that maps onto the depth buffer for one view (§4.3):
//   nMin = originY + 2·zMin − pad,  nMax = originY + H + 2·zMax + pad
// Every visible point of a world whose heights lie in [zMin, zMax] has nearness in the range.
struct DepthRange {
    float nMin = 0.0f;
    float nMax = 1.0f;

    constexpr float span() const { return nMax - nMin; }
    constexpr bool operator==(const DepthRange&) const = default;
};

// originY is the projected row at the framebuffer's top edge (CameraView::origin.y) and height
// the framebuffer's height in pixels.
DepthRange depthRange(float originY, int height, float zMin, float zMax, float pad = kDepthPad);

// D = (nMax − n) / (nMax − nMin): nearer gives a smaller D, for the GL_LEQUAL depth test.
constexpr float depthFromNearness(float n, DepthRange r) {
    return (r.nMax - n) / r.span();
}
constexpr float nearnessFromDepth(float depth, DepthRange r) {
    return r.nMax - depth * r.span();
}

// Reconstructs the world point seen at the centre of framebuffer pixel (col, row) with depth D
// (§4.4); the G-buffer therefore stores no position:
//   n = nMax − D·(nMax − nMin);  sx = originX + col + 0.5;  sy = originY + row + 0.5
//   z = (n − sy) / 2;  y = sy + z;  x = sx
glm::vec3 reconstructWorld(glm::ivec2 pixel, float depth, glm::vec2 origin, DepthRange range);
// The same from a nearness value instead of a depth.
inline glm::vec3 worldFromNearness(glm::vec2 s, float n) {
    const float z = (n - s.y) * 0.5f;
    return {s.x, s.y + z, z};
}

} // namespace obskur
