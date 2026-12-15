#pragma once

// Context-wide gfx entry points: loading GL, clears, draws and read-back (ARCHITECTURE.md §6.4).
// The RAII objects live in buffer.hpp, vertex_array.hpp, texture.hpp, framebuffer.hpp and
// program.hpp; bindings and fixed-function state go through the cache in state.hpp.

#include <glm/ext/vector_uint4_sized.hpp>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include "gfx/vertex_array.hpp"
#include "sim/assets/image.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace obskur::gfx {

using GlProc = void (*)();
using GlLoader = GlProc (*)(const char* name);

// Loads the GL 3.3 core entry points through glad for the current context, resets the state
// cache and, in debug builds, installs the KHR_debug callback. Returns false and logs the
// reason if the context is older than 3.3.
bool init(GlLoader loader);

void setViewport(glm::ivec2 size);
// Clears the whole colour buffer of the bound draw framebuffer (scissor off).
void clear(const glm::vec4& color);
// Clears the whole depth buffer of the bound draw framebuffer to depth (scissor off). Turns
// depth writes on, since glClear honours the depth mask.
void clearDepth(float depth = 1.0f);

// Clears one colour target (draw buffer index) of the bound draw framebuffer, scissor off; the
// G-buffer clears each target to its own value (§9.6).
void clearBuffer(std::uint32_t drawBuffer, const glm::vec4& color);

// Fills a rectangle of one colour target (draw buffer 0 by default) with a solid colour using a
// scissored clear (no shader needed). pos is the bottom-left corner in framebuffer pixels (GL
// convention); size is clipped to the framebuffer.
void fillRect(glm::ivec2 pos, glm::ivec2 size, const glm::vec4& color,
              std::uint32_t drawBuffer = 0);

enum class Primitive : std::uint8_t { Triangles, TriangleStrip, Lines, Points };

// Draws count vertices from first with the bound program, instanceCount times.
void draw(const VertexArray& vao, Primitive primitive, int first, int count, int instanceCount = 1);
// Draws count indices starting at index firstIndex of the vertex array's index buffer.
void drawIndexed(const VertexArray& vao, Primitive primitive, int count, std::size_t firstIndex = 0,
                 int instanceCount = 1);

// Draw calls issued through draw() and drawIndexed() since the last reset. The engine resets
// them per frame and reports the game frame's draws (roadmap M1.4: 10k sprites in ≤ 3 draws).
struct DrawCounters {
    std::uint64_t drawCalls = 0;
    std::uint64_t instances = 0; // instances over all draw calls
};
DrawCounters drawCounters();
void resetDrawCounters();

// Reads one RGBA8 pixel from the bound read framebuffer. Row 0 is the bottom (GL convention).
glm::u8vec4 readPixel(int x, int y);

// Reads a whole size.x × size.y region from the bound read framebuffer into an RGBA8 image with
// rows top to bottom (image convention, flipped from GL). Must run before the buffer swap.
assets::Image readImage(glm::ivec2 size);

// Reads the depth buffer of the bound read framebuffer as floats in [0, 1], size.x × size.y,
// rows top to bottom (index row · size.x + col).
std::vector<float> readDepth(glm::ivec2 size);

} // namespace obskur::gfx
