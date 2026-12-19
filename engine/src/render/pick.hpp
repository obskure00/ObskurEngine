#pragma once

// CPU picking of sprites (ARCHITECTURE.md §9.12, §17, roadmap M10.1). Extraction can record, next
// to the render list, which entity each sprite quad belongs to; picking then tests those quads at
// a pixel against the atlas's CPU alpha bitmasks and the quads' nearness planes, the same way
// the depth test resolves them on the GPU, with no read-back. GL-free, so the headless unit
// tests link it (obskur_render_policy).

#include "render/quad.hpp"
#include "render/terrain_quads.hpp"

#include <cstdint>
#include <optional>
#include <span>

namespace obskur::render {

// One sprite quad and its entity (entt::to_integral), as extraction appended it.
struct PickEntry {
    QuadInstance quad{};
    std::uint32_t entity = 0;
    Layer layer = Layer::Opaque;
};

struct SpritePick {
    std::uint32_t entity = 0;
    float nearness = 0.0f; // as the depth test sees it (ε and depth bias included)
    glm::ivec2 texel{0, 0}; // the sprite's texel under the pixel, from its top-left
};

// The atlas texel a quad shows at target pixel `pixel`, or nullopt outside the quad. Flips are
// undone; a swaying quad (padded on both sides) is read as if it stood still.
std::optional<glm::ivec2> quadTexelAt(const QuadInstance& q, glm::ivec2 pixel);

// The nearest entry whose texel at target pixel `pixel` is opaque. origin is the world pixel at
// target pixel (0, 0) (CameraView::origin), so planes are evaluated in projected world pixels.
// Of equal nearness the overlay layer wins, then the later entry (drawing order). Reflections
// are never picked.
std::optional<SpritePick> pickSprite(std::span<const PickEntry> entries, glm::ivec2 pixel,
                                     glm::ivec2 origin, const TexelOpaque& opaque,
                                     const std::function<bool(std::uint32_t)>& accept = {});

} // namespace obskur::render
