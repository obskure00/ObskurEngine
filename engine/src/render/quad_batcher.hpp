#pragma once

// The instanced quad batcher (ARCHITECTURE.md §9.3, roadmap M1.4): uploads a RenderList into one
// persistent, grow-only instance buffer and draws each batch with one instanced draw of a
// four-vertex strip. The vertex shader places the integer rect without scaling it and the
// fragment shader fetches texels with integer maths, so every texel lands exactly on one pixel.

#include "gfx/buffer.hpp"
#include "gfx/program.hpp"
#include "gfx/texture.hpp"
#include "gfx/vertex_array.hpp"
#include "render/quad.hpp"

#include <glm/vec2.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace obskur::render {

struct QuadBatcherStats {
    std::size_t quads = 0;          // instances drawn by the last draw()
    std::size_t batches = 0;        // draw calls issued by the last draw()
    std::size_t capacity = 0;       // instances the GPU buffer holds
    std::uint64_t growths = 0;      // times the GPU buffer had to grow, since creation
};

class QuadBatcher {
public:
    // Builds the program and vertex array. Needs a current GL 3.3 context. Returns nullptr and
    // puts the reason into *error on failure.
    static std::unique_ptr<QuadBatcher> create(std::string* error);

    // Draws list into the bound framebuffer, whose size is target. textures[i] is the texture
    // array for QuadBatch::texture == i; batches whose texture is missing or empty are skipped.
    // Texels with alpha 0 are discarded (binary alpha, §9.2); every other texel is multiplied by
    // the instance tint (identity tint: copied exactly).
    void draw(const RenderList& list, std::span<const gfx::TextureArray* const> textures,
              glm::ivec2 target);

    const QuadBatcherStats& stats() const { return stats_; }

private:
    QuadBatcher() = default;
    void reserve(std::size_t instances);
    void pointAttributes(std::size_t firstInstance);

    gfx::Program program_;
    gfx::Buffer instances_; // persistent, grow-only (§9.2)
    gfx::VertexArray vao_;
    std::size_t attributeBase_ = 0; // first instance the attribute pointers start at
    QuadBatcherStats stats_;
};

} // namespace obskur::render
