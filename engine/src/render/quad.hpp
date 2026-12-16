#pragma once

// The universal quad and the render list (ARCHITECTURE.md §9.2, §9.3, roadmap M1.4). GL-free, so
// the headless unit tests can link it (obskur_render_policy). render/quad_batcher.hpp uploads a
// RenderList into a persistent instance buffer and draws it.

#include "core/projection.hpp"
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
    float plane[3];        // nearness plane n = a·sx + b·sy + c, projected world coordinates
    std::uint32_t tint;    // RGBA8 multiplicative tint, R in the low byte; see packTint
    std::uint32_t flags;   // surface kind (bits 0–1); material and map bits later
    std::uint16_t animMs;  // tile animation frame duration
    std::uint16_t glow;    // emissive strength for bloom: 0 = 1.0, otherwise (glow − 1) / 256
    std::uint32_t palette; // palette fx (M8.6): bits 0–7 cycle table, 8–15 swap table (0: none)
};
static_assert(sizeof(QuadInstance) == 48, "QuadInstance is the GPU vertex layout");
constexpr std::uint32_t paletteBits(std::uint8_t cycle, std::uint8_t swap) {
    return std::uint32_t(cycle) | std::uint32_t(swap) << 8;
}
static_assert(std::endian::native == std::endian::little,
              "tint bytes are read as RGBA unorm8; big-endian targets need a swizzle");

// A sprite's emissive strength (§9.7, roadmap M7.6) as QuadInstance::glow: the default 1 is 0,
// so quads that never set it bloom at full strength; 0 to 255 in steps of 1/256.
constexpr std::uint16_t glowCode(float strength) {
    if (strength == 1.0f) return 0;
    const float c = strength <= 0.0f ? 0.0f : (strength >= 255.0f ? 255.0f : strength);
    return static_cast<std::uint16_t>(static_cast<int>(c * 256.0f + 0.5f) + 1); // ≤ 65281
}
constexpr float glowStrength(std::uint16_t code) {
    return code == 0 ? 1.0f : float(code - 1) / 256.0f;
}

inline constexpr std::uint16_t kUvFlipBit = 0x8000;
inline constexpr std::uint16_t kUvSizeMask = 0x7FFF;
inline constexpr std::uint32_t kTintIdentity = 0xFFFFFFFFu;

enum Flip : std::uint8_t {
    FlipNone = 0,
    FlipX = 1, // mirror left to right
    FlipY = 2, // mirror top to bottom
};

// What kind of surface a quad is (§4.3): it picks the nearness plane and, from M5, the default
// normal (§9.4). Stored in the low bits of QuadInstance::flags.
enum class SurfaceKind : std::uint8_t {
    Flat = 0, // horizontal: floors, cliff tops, rugs, water
    Upright = 1, // vertical, facing the camera: characters, walls, cliff faces, trees
    Plane = 2, // any other plane: ramps, stairs, slanted roofs
};
inline constexpr std::uint32_t kSurfaceKindMask = 0x3u;
// The quad reads a per-texel depth offset from the material array (§4.6): drawn by the
// depth-offset shader variant.
inline constexpr std::uint32_t kFlagDepthOffset = 1u << 2;
// Unlit (emissive particles, M8.1): the tinted texels are the quad's light. In the G-buffer its
// albedo is black and its emissive is the tinted texel; translucent, it blends without light.
inline constexpr std::uint32_t kFlagUnlit = 1u << 3;
// Ground cover (M8.3): the vertex shader works out the lean from the wind field and the actors
// nearby (QuadView::wind); bits 16–31 hold the sway per unit of fx::swayAt and bits 8–15 the
// bend away from actors in 1/16 pixels.
inline constexpr std::uint32_t kFlagWindSway = 1u << 4;
// Water (M8.5): its texels write the water material id into the G-buffer, which reflections
// draw onto and which glints as if wet.
inline constexpr std::uint32_t kFlagWater = 1u << 5;
// Occlusion reveal (M8.7): dithered out near the reveal focus when nearer than it.
inline constexpr std::uint32_t kFlagReveal = 1u << 6;
// Hit flash (M12.7): opaque texels are replaced by the tint as emissive light (Sprite::flash).
inline constexpr std::uint32_t kFlagFlash = 1u << 7;
inline constexpr int kBendShift = 8;
constexpr std::uint32_t bendBits(float pixels) {
    const float c = pixels <= 0.0f ? 0.0f : (pixels >= 15.9375f ? 15.9375f : pixels);
    return static_cast<std::uint32_t>(static_cast<int>(c * 16.0f + 0.5f)) << kBendShift;
}
constexpr float bendOf(std::uint32_t flags) {
    return float((flags >> kBendShift) & 0xFFu) / 16.0f;
}
// Wind sway (§11, M8.2): bits 16–31 hold the lean of the top row in 1/16 pixels (int16, + right).
// The rect is padded by ceil(|lean|) on both sides; the shader shifts each row by
// round(lean · h²) whole pixels, h the row's height over the image (0 at the bottom, 1 at the top).
inline constexpr int kSwayShift = 16;
constexpr std::uint32_t swayBits(float lean) {
    const float c = lean < -2047.0f ? -2047.0f : (lean > 2047.0f ? 2047.0f : lean);
    const int v = static_cast<int>(c * 16.0f + (c < 0.0f ? -0.5f : 0.5f));
    return static_cast<std::uint32_t>(static_cast<std::uint16_t>(static_cast<std::int16_t>(v)))
           << kSwayShift;
}
constexpr float swayLean(std::uint32_t flags) {
    return float(static_cast<std::int16_t>(static_cast<std::uint16_t>(flags >> kSwayShift))) /
           16.0f;
}

// The shader variant that draws a quad (§9.2: the opaque bucket is ordered by pipeline).
enum class QuadPipeline : std::uint8_t { Basic = 0, DepthOffset = 1 };
inline constexpr std::size_t kPipelineCount = 2;
inline QuadPipeline pipelineOf(std::uint32_t flags) {
    return (flags & kFlagDepthOffset) != 0 ? QuadPipeline::DepthOffset : QuadPipeline::Basic;
}

// Where a quad draws (§4.6, §9.2). Opaque quads test and write depth; overlay quads (a sword
// swing over a ledge, hit sparks) test depth but do not write it, and draw after every opaque.
// Translucent quads (smoke, glass, §9.9) blend over the composited colour after lighting, tested
// against the opaque depth without writing it, far to near.
// Reflection quads (M8.5) are sprites mirrored into the water, drawn onto C after the composite
// where the G-buffer holds water (QuadBatcher::drawReflections).
enum class Layer : std::uint8_t { Opaque = 0, Overlay = 1, Translucent = 2, Reflection = 3 };
inline constexpr std::size_t kLayerCount = 4;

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

// Gives the quad its nearness plane and surface kind. The stored plane includes the foot-tie bias
// ε = kUprightBias for uprights (§4.7) and depthBias (§4.6, positive = nearer).
void setNearness(QuadInstance& quad, const NearnessPlane& plane, SurfaceKind kind,
                 float depthBias = 0.0f);
inline SurfaceKind surfaceKind(const QuadInstance& q) {
    return static_cast<SurfaceKind>(q.flags & kSurfaceKindMask);
}
inline NearnessPlane nearnessPlane(const QuadInstance& q) {
    return {q.plane[0], q.plane[1], q.plane[2]};
}

// The top-left corner, in projected world pixels, of a sprite whose pivot texel stands on the
// foot point `foot`. The snapped foot (§4.7) is a pixel corner; the pivot texel sits just above
// and right of it, so every texel of a sprite whose pivot is its bottom row is above the base
// row sb and the sprite is never cut by the floor it stands on (§4.5).
glm::ivec2 billboardSpritePos(glm::vec3 foot, glm::ivec2 pivot);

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
    QuadPipeline pipeline = QuadPipeline::Basic;
    std::uint32_t first = 0; // index of the first instance
    std::uint32_t count = 0;
};

// The quad buckets of the render list (§9.2), one per layer. Depth resolves visibility; quads
// of equal nearness keep submission order (the later one wins, GL_LEQUAL), which is the stable
// tie order (§4.7). Consecutive instances of a layer with the same texture and pipeline (from
// the quad's flags) form one batch.
// clear() keeps the storage, so steady frames allocate nothing.
class RenderList {
public:
    void clear();
    // Adds one quad that samples texture. Quads with an empty rect or uv size are dropped.
    void add(const QuadInstance& quad, std::uint32_t texture = 0, Layer layer = Layer::Opaque);

    std::span<const QuadInstance> quads(Layer layer = Layer::Opaque) const {
        return buckets_[index(layer)].quads;
    }
    std::span<const QuadBatch> batches(Layer layer = Layer::Opaque) const {
        return buckets_[index(layer)].batches;
    }
    std::size_t size() const;
    bool empty() const { return size() == 0; }
    std::size_t capacity(Layer layer = Layer::Opaque) const {
        return buckets_[index(layer)].quads.capacity();
    }

private:
    struct Bucket {
        std::vector<QuadInstance> quads;
        std::vector<QuadBatch> batches;
    };
    static std::size_t index(Layer layer) { return static_cast<std::size_t>(layer); }
    Bucket buckets_[kLayerCount];
};

} // namespace obskur::render
