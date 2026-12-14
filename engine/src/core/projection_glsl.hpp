#pragma once

// The GLSL include that mirrors core/projection.hpp (ARCHITECTURE.md §4.2–4.4, roadmap M2.1).
// Shader loaders serve it at kProjectionGlslPath, so a shader uses it with
//   #include "core/projection.glsl"
// Snapping (§4.7) happens during extraction on the CPU and has no GLSL counterpart.
//
// Planes travel as vec3(a, b, c) and depth ranges as vec2(nMin, nMax). Projected world
// coordinates and framebuffer pixels are as in core/projection.hpp; a fragment shader gets its
// pixel with obskurPixel(gl_FragCoord.xy, framebuffer height), which flips GL's bottom-up rows.

#include <string_view>

namespace obskur {

inline constexpr std::string_view kProjectionGlslPath = "core/projection.glsl";

inline constexpr std::string_view kProjectionGlsl = R"(#pragma once
// Oblique projection (§4.2): projected world coordinates (x, y - z).
vec2 obskurProject(vec3 world) {
    return vec2(world.x, world.y - world.z);
}

// Nearness (§4.3): y + z, larger = closer to the camera.
float obskurNearness(vec3 world) {
    return world.y + world.z;
}

// A nearness plane (a, b, c): n = a*sx + b*sy + c over projected world coordinates.
float obskurPlaneNearness(vec3 plane, vec2 s) {
    return plane.x * s.x + plane.y * s.y + plane.z;
}
vec3 obskurFlatPlane(float z0) {
    return vec3(0.0, 1.0, 2.0 * z0);
}
vec3 obskurUprightPlane(float y0) {
    return vec3(0.0, -1.0, 2.0 * y0);
}

// Depth mapping (§4.3), range = (nMin, nMax): nearer gives a smaller depth.
float obskurDepthFromNearness(float n, vec2 range) {
    return (range.y - n) / (range.y - range.x);
}
float obskurNearnessFromDepth(float depth, vec2 range) {
    return range.y - depth * (range.y - range.x);
}

// The framebuffer pixel (col, row) of a fragment, row 0 at the top.
ivec2 obskurPixel(vec2 fragCoord, int framebufferHeight) {
    return ivec2(int(fragCoord.x), framebufferHeight - 1 - int(fragCoord.y));
}

// The projected world coordinates of a pixel's centre; origin is the projected point at the
// framebuffer's top-left corner (CameraView::origin).
vec2 obskurPixelCentre(ivec2 pixel, vec2 origin) {
    return origin + vec2(pixel) + 0.5;
}

// World position from nearness at projected point s (§4.4).
vec3 obskurWorldFromNearness(vec2 s, float n) {
    float z = (n - s.y) * 0.5;
    return vec3(s.x, s.y + z, z);
}

// World position of the point seen at a pixel's centre with the given depth (§4.4).
vec3 obskurReconstructWorld(ivec2 pixel, float depth, vec2 origin, vec2 range) {
    return obskurWorldFromNearness(obskurPixelCentre(pixel, origin),
                                   obskurNearnessFromDepth(depth, range));
}
)";

} // namespace obskur
