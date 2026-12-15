#include "render/extract.hpp"

#include "core/projection.hpp"
#include "sim/scene/scene.hpp"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>

namespace obskur::render {

namespace {

struct Item {
    std::uint64_t key; // layer, pipeline, entity id: the draw order
    float nearness;    // of the foot point: translucent quads draw far to near (§9.9)
    QuadInstance quad;
};

std::uint64_t layerOf(const Item& item) {
    return item.key >> 40;
}

} // namespace

glm::vec3 interpolate(glm::vec3 previous, glm::vec3 current, float alpha) {
    return previous + (current - previous) * alpha;
}

// How many times a segment prop draws its image (§4.6).
int segmentCopies(const scene::SegmentProp& seg) {
    if (seg.section <= 0.0f) return 1;
    const float len = glm::length(seg.b);
    return std::max(1, static_cast<int>(std::floor(len / seg.section + 0.5f)));
}

ExtractStats extract(const scene::Scene& scene, const ExtractDesc& desc, FrameArena& arena,
                     RenderList& out) {
    using scene::PreviousTransform;
    using scene::Sprite;
    using scene::SpriteKind;
    using scene::Transform;

    ExtractStats stats;
    const entt::registry& registry = scene.registry();
    const auto view = registry.view<const Transform, const Sprite>();
    // An upper bound: every entity with a Transform and a Sprite, plus segment sections.
    std::size_t bound = view.size_hint();
    for (const auto [e, seg] : registry.view<const scene::SegmentProp>().each()) {
        bound += static_cast<std::size_t>(segmentCopies(seg) - 1);
    }
    if (bound == 0) return stats;
    std::span<Item> items = arena.allocateArray<Item>(bound);
    std::size_t count = 0;

    for (const auto [e, t, s] : view.each()) {
        if (!s.visible) continue;
        ++stats.sprites;
        // Outside the table, or a slot without a region (an asset still loading or freed).
        if (s.image >= desc.images.size() || desc.images[s.image].size.x <= 0) {
            ++stats.skipped;
            continue;
        }
        AtlasRegion region = desc.images[s.image];
        if (s.srcSize.x > 0 && s.srcSize.y > 0) {
            // A sheet frame: clipped to the image, so a bad rectangle cannot read its neighbours.
            const glm::ivec2 lo = glm::clamp(s.srcPos, glm::ivec2(0), region.size);
            const glm::ivec2 hi = glm::clamp(s.srcPos + s.srcSize, lo, region.size);
            region.pos += lo;
            region.size = region.capacity = hi - lo;
            if (region.size.x <= 0 || region.size.y <= 0) {
                ++stats.skipped;
                continue;
            }
        }
        glm::vec3 foot{t.x, t.y, t.z};
        if (const auto* prev = registry.try_get<PreviousTransform>(e)) {
            foot = interpolate({prev->x, prev->y, prev->z}, foot, desc.alpha);
        }

        glm::ivec2 pos{0, 0};
        NearnessPlane plane;
        SurfaceKind kind = SurfaceKind::Upright;
        switch (s.kind) {
        case SpriteKind::Billboard:
            pos = billboardSpritePos(foot, s.pivot);
            plane = billboardPlaneAtFoot(foot);
            break;
        case SpriteKind::Flat:
            pos = snapToPixel(foot) - s.pivot;
            plane = flatPlane(foot.z);
            kind = SurfaceKind::Flat;
            break;
        case SpriteKind::SouthFace:
            pos = snapToPixel(foot) - s.pivot;
            plane = southFacePlane(foot.y);
            break;
        case SpriteKind::EastFace:
            pos = snapToPixel(foot) - s.pivot;
            plane = eastFacePlane(foot.x);
            break;
        case SpriteKind::Segment:
            pos = snapToPixel(foot) - s.pivot;
            plane = billboardPlaneAtFoot(foot); // a prop without a segment, or one seen edge-on
            if (const auto* seg = registry.try_get<scene::SegmentProp>(e)) {
                const glm::vec3 b{seg->b, 0.0f};
                if (const auto p = planeThrough(foot, foot + b, foot + glm::vec3(0, 0, 1))) {
                    plane = *p;
                }
            }
            break;
        }
        // A segment prop with sections draws its image once per section along the segment.
        int copies = 1;
        glm::vec3 step{0.0f};
        if (s.kind == SpriteKind::Segment) {
            if (const auto* seg = registry.try_get<scene::SegmentProp>(e)) {
                copies = segmentCopies(*seg);
                step = glm::vec3(seg->b / float(copies), 0.0f);
            }
        }
        for (int i = 0; i < copies; ++i) {
            glm::ivec2 at = pos;
            if (i > 0) at = snapToPixel(foot + step * float(i)) - s.pivot;
            at -= desc.origin;
            if (!visibleIn(at, region.size, desc.target)) {
                ++stats.culled;
                continue;
            }
            if (count == items.size()) break; // more copies than the bound allows
            QuadInstance q = makeSpriteQuad(at, region, s.flip, packTint(s.tint));
            q.glow = glowCode(s.emissiveStrength);
            setNearness(q, plane, kind, s.depthBias);
            const Layer layer = s.translucent ? Layer::Translucent
                                : s.overlay   ? Layer::Overlay
                                              : Layer::Opaque;
            const auto pipeline = static_cast<std::uint64_t>(pipelineOf(q.flags));
            const auto id = static_cast<std::uint64_t>(entt::to_integral(e));
            const glm::vec3 at3 = foot + step * float(i);
            items[count++] = {.key = static_cast<std::uint64_t>(layer) << 40 | pipeline << 32 | id,
                              .nearness = at3.x + at3.y + at3.z + s.depthBias,
                              .quad = q};
        }
    }

    // Opaque and overlay quads by pipeline, then id; translucent quads far to near (smaller
    // nearness first), ties by id, so blending composes in a stable order.
    std::sort(items.begin(), items.begin() + static_cast<std::ptrdiff_t>(count),
              [](const Item& a, const Item& b) {
                  const std::uint64_t la = layerOf(a);
                  if (la != layerOf(b)) return la < layerOf(b);
                  if (la == static_cast<std::uint64_t>(Layer::Translucent) &&
                      a.nearness != b.nearness) {
                      return a.nearness < b.nearness;
                  }
                  return a.key < b.key;
              });
    for (std::size_t i = 0; i < count; ++i) {
        out.add(items[i].quad, desc.texture, static_cast<Layer>(layerOf(items[i])));
    }
    stats.quads = count;
    return stats;
}

} // namespace obskur::render
