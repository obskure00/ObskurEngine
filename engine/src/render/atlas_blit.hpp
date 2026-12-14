#pragma once

// Draws atlas regions into the low-resolution target, one texel per pixel (roadmap M1.3). This is
// the placeholder sprite path for the sandbox, the debug overlay and the atlas golden: one draw per
// region. The instanced quad batcher (M1.4) replaces it for real scenes.

#include "gfx/program.hpp"
#include "gfx/texture.hpp"
#include "gfx/vertex_array.hpp"
#include "render/atlas_packer.hpp"

#include <glm/vec2.hpp>

#include <memory>
#include <string>

namespace obskur::render {

class AtlasBlit {
public:
    // Builds the program. Needs a current GL 3.3 context. Returns nullptr and puts the reason
    // into *error on failure.
    static std::unique_ptr<AtlasBlit> create(std::string* error);

    // Draws region from pages at pos (top-left corner, y down, target pixels) into the bound
    // framebuffer, whose size is target. Texels with alpha 0 are discarded (sprites have binary
    // alpha, §9.2); every other texel is copied exactly.
    void draw(const gfx::TextureArray& pages, const AtlasRegion& region, glm::ivec2 pos,
              glm::ivec2 target) const;

private:
    AtlasBlit() = default;

    gfx::Program program_;
    gfx::VertexArray empty_; // the quad's corners come from gl_VertexID
};

} // namespace obskur::render
