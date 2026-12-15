#include "render/surface.hpp"

#include <glm/geometric.hpp>

#include <cmath>

namespace obskur::render {

SurfaceBasis surfaceBasis(const NearnessPlane& plane) {
    // World from projected (sx, sy) and nearness n (§4.4): z = (n − 2·sy)/3, x = sy + z + sx/2,
    // y = sy + z − sx/2, with dn/dsx = a and dn/dsy = b.
    const float dzx = plane.a / 3.0f;
    const float dzy = (plane.b - 2.0f) / 3.0f;
    const glm::vec3 dx{dzx + 0.5f, dzx - 0.5f, dzx};
    const glm::vec3 dy{1.0f + dzy, 1.0f + dzy, dzy};
    SurfaceBasis b;
    b.up = glm::normalize(-dy);
    b.right = glm::normalize(dx - glm::dot(dx, b.up) * b.up);
    b.toward = glm::cross(b.up, b.right);
    return b;
}

glm::vec3 defaultNormal(const NearnessPlane& plane) {
    const glm::vec3 toward = surfaceBasis(plane).toward;
    const float billboard = (toward.x + toward.y) * std::sqrt(0.5f);
    if (billboard > 0.999f) return glm::normalize(glm::vec3(0.42f, 0.42f, 0.8f));
    return toward;
}

glm::vec3 worldNormal(const SurfaceBasis& basis, glm::vec3 tangent) {
    return glm::normalize(basis.right * tangent.x + basis.up * tangent.y +
                          basis.toward * tangent.z);
}

glm::vec3 encodeNormal(glm::vec3 n) {
    return glm::floor((n * 0.5f + 0.5f) * 255.0f + 0.5f);
}

} // namespace obskur::render
