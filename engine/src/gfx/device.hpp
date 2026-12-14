#pragma once

#include <glm/ext/vector_uint4_sized.hpp>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "sim/assets/image.hpp"

#include <cstdint>

namespace obskur::gfx {

using GlProc = void (*)();
using GlLoader = GlProc (*)(const char* name);

// Loads the GL 3.3 core entry points through glad. The context must be current.
// Returns false and logs the reason if the context is older than 3.3.
bool init(GlLoader loader);

void setViewport(glm::ivec2 size);
void clear(const glm::vec4& color);

// Fills a rectangle with a solid colour using a scissored clear (no shader needed). pos is the
// bottom-left corner in framebuffer pixels (GL convention); size is clipped to the framebuffer.
void fillRect(glm::ivec2 pos, glm::ivec2 size, const glm::vec4& color);

// Reads one RGBA8 pixel from the current read buffer. Row 0 is the bottom (GL convention).
glm::u8vec4 readPixel(int x, int y);

// Reads a whole size.x × size.y region from the current read buffer into an RGBA8 image with
// rows top to bottom (image convention, flipped from GL). Must run before the buffer swap.
assets::Image readImage(glm::ivec2 size);

} // namespace obskur::gfx
