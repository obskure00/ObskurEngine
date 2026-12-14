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

void setNearness(QuadInstance& quad, const NearnessPlane& plane, SurfaceKind kind,
                 float depthBias) {
    const float bias = depthBias + (kind == SurfaceKind::Upright ? kUprightBias : 0.0f);
    const NearnessPlane p = plane.biased(bias);
    quad.plane[0] = p.a;
    quad.plane[1] = p.b;
    quad.plane[2] = p.c;
    quad.flags = (quad.flags & ~kSurfaceKindMask) | static_cast<std::uint32_t>(kind);
}

glm::ivec2 billboardSpritePos(glm::vec3 foot, glm::ivec2 pivot) {
    const glm::ivec2 s = snapToPixel(foot);
    return {s.x - pivot.x, s.y - 1 - pivot.y};
}

bool visibleIn(glm::ivec2 pos, glm::ivec2 size, glm::ivec2 target) {
    return size.x > 0 && size.y > 0 && pos.x < target.x && pos.y < target.y && pos.x + size.x > 0 &&
           pos.y + size.y > 0;
}

void RenderList::clear() {
    for (Bucket& b : buckets_) {
        b.quads.clear();
        b.batches.clear();
    }
}

std::size_t RenderList::size() const {
    std::size_t n = 0;
    for (const Bucket& b : buckets_) n += b.quads.size();
    return n;
}

void RenderList::add(const QuadInstance& quad, std::uint32_t texture, Layer layer) {
    if (quad.rect[2] <= 0 || quad.rect[3] <= 0) return;
    const glm::ivec2 uv = uvSize(quad);
    if (uv.x == 0 || uv.y == 0) return;
    Bucket& b = buckets_[index(layer)];
    const QuadPipeline pipeline = pipelineOf(quad.flags);
    if (b.batches.empty() || b.batches.back().texture != texture ||
        b.batches.back().pipeline != pipeline) {
        b.batches.push_back({.texture = texture,
                             .pipeline = pipeline,
                             .first = static_cast<std::uint32_t>(b.quads.size()),
                             .count = 0});
    }
    b.quads.push_back(quad);
    ++b.batches.back().count;
}

} // namespace obskur::render
