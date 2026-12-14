#pragma once

// The universal quad and the render list (ARCHITECTURE.md §9.2, §9.3, roadmap M1.4). GL-free, so
// the headless unit tests can link it (obskur_render_policy). render/quad_batcher.hpp uploads a
// RenderList into a persistent instance buffer and draws it.

#include "render/atlas_packer.hpp"

#include <glm/ext/vector_uint4_sized.hpp>
#include <glm/vec2.hpp>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace obskur::render {

// One instance of the universal quad (§9.3): a screen-aligned, texel-aligned rectangle. The
// layout is the GPU vertex layout (one VBO, divisor 1), so it is tightly packed and fixed.
struct QuadInstance {
    std::int16_t rect[4];  // x, y, w, h in target pixels: top-left corner, y down
    std::uint16_t uv[4];   // atlas texel x, y, w, h; bit 15 of w and h flips x and y
    std::uint16_t page;    // texture-array layer
    std::uint16_t animFrames; // tile animation frame count (1 = still)
    float plane[3];        // nearness plane n(sx, sy) = a·sx + b·sy + c (depth, M2)
    std::uint32_t tint;    // RGBA8 multiplicative tint, R in the low byte; see packTint
    std::uint32_t flags;   // surface kind, material and map bits (M2 on)
    std::uint16_t animMs;  // tile animation frame duration
    std::uint16_t pad;
};
static_assert(sizeof(QuadInstance) == 44, "QuadInstance is the GPU vertex layout");
static_assert(std::endian::native == std::endian::little,
              "tint bytes are read as RGBA unorm8; big-endian targets need a swizzle");

inline constexpr std::uint16_t kUvFlipBit = 0x8000;
inline constexpr std::uint16_t kUvSizeMask = 0x7FFF;
inline constexpr std::uint32_t kTintIdentity = 0xFFFFFFFFu;

enum Flip : std::uint8_t {
    FlipNone = 0,
    FlipX = 1, // mirror left to right
    FlipY = 2, // mirror top to bottom
};

constexpr std::uint32_t packTint(glm::u8vec4 c) {
    return std::uint32_t(c.r) | std::uint32_t(c.g) << 8 | std::uint32_t(c.b) << 16 |
           std::uint32_t(c.a) << 24;
}
constexpr glm::u8vec4 unpackTint(std::uint32_t t) {
    return {std::uint8_t(t & 0xFF), std::uint8_t(t >> 8 & 0xFF), std::uint8_t(t >> 16 & 0xFF),
            std::uint8_t(t >> 24)};
}

// A sprite: the whole atlas region drawn one texel per pixel with its top-left corner at pos
// (target pixels, y down). pos must fit in int16 (callers cull first, see visibleIn).
QuadInstance makeSpriteQuad(glm::ivec2 pos, const AtlasRegion& region, std::uint8_t flip = FlipNone,
                            std::uint32_t tint = kTintIdentity);

// Whether a rectangle at pos of size overlaps a target of the given size. Extraction culls with
// it (§9.2) before building quads, which also keeps every rect inside the int16 range.
bool visibleIn(glm::ivec2 pos, glm::ivec2 size, glm::ivec2 target);

// Uses the uv flip bits and size mask.
inline bool flippedX(const QuadInstance& q) {
    return (q.uv[2] & kUvFlipBit) != 0;
}
inline bool flippedY(const QuadInstance& q) {
    return (q.uv[3] & kUvFlipBit) != 0;
}
inline glm::ivec2 uvSize(const QuadInstance& q) {
    return {q.uv[2] & kUvSizeMask, q.uv[3] & kUvSizeMask};
}

// One draw: a run of instances that read the same texture array. Pages are per instance (a
// texture-array layer), so instances on different pages share a draw.
struct QuadBatch {
    std::uint32_t texture = 0; // which texture array, by the caller's numbering
    std::uint32_t first = 0;   // index of the first instance
    std::uint32_t count = 0;
};

// The quad bucket of the render list (§9.2). Instances keep submission order, which is painter's
// order until the depth buffer arrives (M2), and consecutive instances with the same texture
// form one batch. clear() keeps the storage, so steady frames allocate nothing.
class RenderList {
public:
    void clear();
    // Adds one quad that samples texture. Quads with an empty rect or uv size are dropped.
    void add(const QuadInstance& quad, std::uint32_t texture = 0);

    std::span<const QuadInstance> quads() const { return quads_; }
    std::span<const QuadBatch> batches() const { return batches_; }
    bool empty() const { return quads_.empty(); }
    std::size_t capacity() const { return quads_.capacity(); }

private:
    std::vector<QuadInstance> quads_;
    std::vector<QuadBatch> batches_;
};

} // namespace obskur::render
