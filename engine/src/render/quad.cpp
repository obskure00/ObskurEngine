#include "render/quad.hpp"

#include <cassert>

namespace obskur::render {

QuadInstance makeSpriteQuad(glm::ivec2 pos, const AtlasRegion& region, std::uint8_t flip,
                            std::uint32_t tint) {
    assert(region.size.x >= 0 && region.size.x <= kUvSizeMask);
    assert(region.size.y >= 0 && region.size.y <= kUvSizeMask);
    QuadInstance q{};
    q.rect[0] = static_cast<std::int16_t>(pos.x);
    q.rect[1] = static_cast<std::int16_t>(pos.y);
    q.rect[2] = static_cast<std::int16_t>(region.size.x);
    q.rect[3] = static_cast<std::int16_t>(region.size.y);
    q.uv[0] = static_cast<std::uint16_t>(region.pos.x);
    q.uv[1] = static_cast<std::uint16_t>(region.pos.y);
    q.uv[2] = static_cast<std::uint16_t>(region.size.x | ((flip & FlipX) ? kUvFlipBit : 0));
    q.uv[3] = static_cast<std::uint16_t>(region.size.y | ((flip & FlipY) ? kUvFlipBit : 0));
    q.page = region.page;
    q.animFrames = 1;
    q.tint = tint;
    return q;
}

bool visibleIn(glm::ivec2 pos, glm::ivec2 size, glm::ivec2 target) {
    return size.x > 0 && size.y > 0 && pos.x < target.x && pos.y < target.y && pos.x + size.x > 0 &&
           pos.y + size.y > 0;
}

void RenderList::clear() {
    quads_.clear();
    batches_.clear();
}

void RenderList::add(const QuadInstance& quad, std::uint32_t texture) {
    if (quad.rect[2] <= 0 || quad.rect[3] <= 0) return;
    const glm::ivec2 uv = uvSize(quad);
    if (uv.x == 0 || uv.y == 0) return;
    if (batches_.empty() || batches_.back().texture != texture) {
        batches_.push_back(
            {.texture = texture, .first = static_cast<std::uint32_t>(quads_.size()), .count = 0});
    }
    quads_.push_back(quad);
    ++batches_.back().count;
}

} // namespace obskur::render
