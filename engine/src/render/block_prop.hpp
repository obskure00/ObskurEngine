#pragma once

// Block props (ARCHITECTURE.md §4.6, roadmap M2.4): a wide, deep object (a table, a cart, a
// crate) with footprint w × d (along x and y) and height h, drawn by the artist as one image of
// its projected box. In 2:1 isometric the box shows three surfaces: the flat top at z + h, the
// south face at y + d and the east face at x + w. Each gets its own quad and nearness plane, so a
// character can stand on the top, in front of a face or behind the prop.
//
// The image is (w + d) × ((w + d)/2 + h) pixels with the box's top (north) vertex at column d,
// row 0. splitBlockProp cuts it into three same-sized images, each keeping only the texels of
// one surface (by the world point each texel centre shows), ready for the atlas. GL-free.

#include "sim/assets/image.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <array>
#include <cstdint>

namespace obskur::render {

enum class BlockSurface : std::uint8_t { Top = 0, South = 1, East = 2, None = 3 };

// The size of a block prop's image for footprint (w, d, h). w + d must be even.
glm::ivec2 blockPropImageSize(glm::ivec3 footprint);

// Which surface the texel at `texel` of a block prop's image shows.
BlockSurface blockPropSurfaceAt(glm::ivec3 footprint, glm::ivec2 texel);

// The image cut into its top, south and east surfaces (indexed by BlockSurface), each the full
// image size with the other texels transparent. Texels outside the box are dropped.
std::array<assets::Image, 3> splitBlockProp(const assets::Image& image, glm::ivec3 footprint);

} // namespace obskur::render
