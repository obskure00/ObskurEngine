#pragma once

// Space, projection and depth (ARCHITECTURE.md §4.2–4.4, §4.7, roadmap M2.1). Pure functions
// with no GL, so the headless unit tests cover them; core/projection_glsl.hpp holds the matching
// GLSL include, which the render tests check against these functions on a real GPU.
//
// Conventions (§4.1): 2:1 isometric. +x east (screen down-right), +y south (screen down-left),
// +z up. 1 unit of z is 1 pixel; 1 unit along x or y moves the screen by (±1, ½) pixel. An
// entity's position is its foot point.
//
// Two kinds of screen coordinates appear here:
// - projected world coordinates s = (sx, sy) = (x − y, (x + y)/2 − z): where a world point lands on
// an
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

// Isometric projection (§4.2): sx = x − y, sy = (x + y)/2 − z. Every point on the view ray
// (x + t, y + t, z + t) lands on the same s; larger t is closer to the camera.
inline glm::vec2 project(glm::vec3 world) {
    return {world.x - world.y, (world.x + world.y) * 0.5f - world.z};
}

// Nearness (§4.3): distance along the view ray up to a constant scale, larger = closer.
// n = x + y + z = 2·sy + 3·z.
constexpr float nearness(glm::vec3 world) {
    return world.x + world.y + world.z;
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

// A flat (horizontal) surface at height z0: floors, cliff tops, rugs, water. n = 2·sy + 3·z0.
constexpr NearnessPlane flatPlane(float z0) {
    return {0.0f, 2.0f, 3.0f * z0};
}

// A south-facing upright (normal +y) at y0: a south cliff face, a wall along x.
// n = 1.5·sx − sy + 3·y0.
constexpr NearnessPlane southFacePlane(float y0) {
    return {1.5f, -1.0f, 3.0f * y0};
}

// An east-facing upright (normal +x) at x0: an east cliff face, a wall along y.
// n = −1.5·sx − sy + 3·x0.
constexpr NearnessPlane eastFacePlane(float x0) {
    return {-1.5f, -1.0f, 3.0f * x0};
}

// A billboard (characters, trees, most props): an upright card through the foot (x0, y0) that
// faces the camera, spanning world (1, −1, 0) and z. n = 1.5·(x0 + y0) − sy, whatever the
// height of its foot.
constexpr NearnessPlane billboardPlane(float x0, float y0) {
    return {0.0f, -1.0f, 1.5f * (x0 + y0)};
}

// The plane through three world points (§4.3, "any plane": ramps, stairs, slanted roofs), or
// nothing when their projections are collinear: a surface seen edge-on (facing ±x, or containing
// the view ray) covers no pixels and needs no plane.
std::optional<NearnessPlane> planeThrough(glm::vec3 p0, glm::vec3 p1, glm::vec3 p2);

// Snapping (§4.7): extraction rounds each screen coordinate as one value, half up
// (floor(v + 0.5), as the pixel camera does): sx = round(x − y), sy = round((x + y)/2 − z). x,
// y and z are never rounded separately, which would round twice. The result is the projected
// pixel corner of the point.
glm::ivec2 snapToPixel(glm::vec3 world);

// The billboard plane of a sprite whose foot is at `foot`, built from the snapped foot row sb so
// that depth agrees with the pixels drawn (§4.7): n = 3·(sb + z) − sy. At the foot row it ties
// with the flat plane at the foot's height, n = 2·sb + 3·z, which ε then breaks in the
// billboard's favour.
NearnessPlane billboardPlaneAtFoot(glm::vec3 foot);

// Foot-tie bias for uprights (§4.7): uprights win where they meet the floor they stand on.
inline constexpr float kUprightBias = 0.5f;

// Nearness units added above and below the visible range by depthRange (§4.3), so biased quads
// (ε, depthBias) at the edges stay inside [0, 1].
inline constexpr float kDepthPad = 16.0f;

// The nearness range that maps onto the depth buffer for one view (§4.3):
//   nMin = 2·originY + 3·zMin − pad,  nMax = 2·(originY + H) + 3·zMax + pad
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
//   z = (n − 2·sy) / 3;  x = sy + z + sx/2;  y = sy + z − sx/2
glm::vec3 reconstructWorld(glm::ivec2 pixel, float depth, glm::vec2 origin, DepthRange range);
// The same from a nearness value instead of a depth.
inline glm::vec3 worldFromNearness(glm::vec2 s, float n) {
    const float z = (n - 2.0f * s.y) / 3.0f;
    return {s.y + z + 0.5f * s.x, s.y + z - 0.5f * s.x, z};
}

} // namespace obskur
