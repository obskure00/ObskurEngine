#pragma once

// Surface normals for the G-buffer (ARCHITECTURE.md §9.4, §9.6, roadmap M5.2). Every quad's
// tangent-to-world basis comes from its nearness plane: screen up is the world direction of one
// pixel up the surface, screen right the direction of one pixel right made orthogonal to it,
// and toward-the-viewer their cross product. This gives the bases of §9.6 for flats, south and
// east faces and billboards, and a basis for any sloped plane. The quad shader carries the same
// code (render/surface.glsl); this copy is for tests and tools.

#include "core/projection.hpp"

#include <glm/vec3.hpp>

namespace obskur::render {

struct SurfaceBasis {
    glm::vec3 right{1.0f, 0.0f, 0.0f};  // screen right (tangent x)
    glm::vec3 up{0.0f, 0.0f, 1.0f};     // screen up (tangent y)
    glm::vec3 toward{0.0f, 1.0f, 0.0f}; // toward the viewer (tangent z)
};

SurfaceBasis surfaceBasis(const NearnessPlane& plane);

// The analytic normal of a texel without a normal map (§9.4): the surface's own normal, except
// billboards, which point (0.42, 0.42, 0.8) (normalised): toward the camera and up.
glm::vec3 defaultNormal(const NearnessPlane& plane);

// A tangent-space normal (a normal-map texel decoded to [−1, 1]) in world space.
glm::vec3 worldNormal(const SurfaceBasis& basis, glm::vec3 tangent);

// Encodes a world normal into an RGBA8 G-buffer texel's colour: n · 0.5 + 0.5, rounded.
glm::vec3 encodeNormal(glm::vec3 n);

} // namespace obskur::render
