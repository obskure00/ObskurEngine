#pragma once

#include <glm/vec2.hpp>
#include <glm/ext/vector_uint4_sized.hpp>
#include <glm/vec4.hpp>

#include <cstdint>

namespace obskur::gfx {

using GlProc = void (*)();
using GlLoader = GlProc (*)(const char* name);

// Loads the GL 3.3 core entry points through glad. The context must be current.
// Returns false and logs the reason if the context is older than 3.3.
bool init(GlLoader loader);

void setViewport(glm::ivec2 size);
void clear(const glm::vec4& color);

// Reads one RGBA8 pixel from the current read buffer. Row 0 is the bottom (GL convention).
glm::u8vec4 readPixel(int x, int y);

} // namespace obskur::gfx
