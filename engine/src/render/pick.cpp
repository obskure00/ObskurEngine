#include "render/pick.hpp"

namespace obskur::render {

std::optional<glm::ivec2> quadTexelAt(const QuadInstance& q, glm::ivec2 pixel) {
    const glm::ivec2 size = uvSize(q);
    if (size.x <= 0 || size.y <= 0) return std::nullopt;
    glm::ivec2 local = pixel - glm::ivec2(q.rect[0], q.rect[1]);
    local.x -= (q.rect[2] - size.x) / 2; // the sway padding
    if (local.x < 0 || local.y < 0 || local.x >= size.x || local.y >= size.y) return std::nullopt;
    if (flippedX(q)) local.x = size.x - 1 - local.x;
    if (flippedY(q)) local.y = size.y - 1 - local.y;
    return local;
}

std::optional<SpritePick> pickSprite(std::span<const PickEntry> entries, glm::ivec2 pixel,
                                     glm::ivec2 origin, const TexelOpaque& opaque,
                                     const std::function<bool(std::uint32_t)>& accept) {
    const glm::vec2 centre = glm::vec2(pixel + origin) + 0.5f;
    std::optional<SpritePick> best;
    Layer bestLayer = Layer::Opaque;
    for (const PickEntry& e : entries) {
        if (e.layer == Layer::Reflection) continue;
        const auto local = quadTexelAt(e.quad, pixel);
        if (!local || (accept && !accept(e.entity))) continue;
        const glm::ivec2 texel = glm::ivec2(e.quad.uv[0], e.quad.uv[1]) + *local;
        if (!opaque(static_cast<int>(e.quad.page), texel)) continue;
        const float n = nearnessPlane(e.quad).at(centre);
        if (best) {
            if (n < best->nearness) continue;
            if (n == best->nearness && bestLayer == Layer::Overlay && e.layer != Layer::Overlay)
                continue;
        }
        best = SpritePick{.entity = e.entity, .nearness = n, .texel = *local};
        bestLayer = e.layer;
    }
    return best;
}

} // namespace obskur::render
