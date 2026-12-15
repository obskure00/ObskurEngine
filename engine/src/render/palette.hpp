#pragma once

// Palette mode (ARCHITECTURE.md §9.11, roadmap M7.1): a 64³ nearest-colour LUT in OKLab, built
// on the GPU when a palette is set. Slice z of the LUT holds, for every sRGB-encoded colour
// (x, y, z)/63, the palette colour nearest to it in OKLab (the first of equally near ones). The
// resolve pass offsets each pixel by a world-anchored Bayer value and looks it up, so every
// output pixel is a palette colour (invariant 4).

#include "gfx/buffer.hpp"
#include "gfx/framebuffer.hpp"
#include "gfx/program.hpp"
#include "gfx/texture.hpp"
#include "gfx/vertex_array.hpp"
#include "sim/assets/palette.hpp"

#include <memory>
#include <string>

namespace obskur::render {

inline constexpr int kPaletteLutSize = 64;

class PaletteLut {
public:
    static std::unique_ptr<PaletteLut> create(std::string* error);

    // Builds the LUT for `palette` (1–256 colours): one draw per slice.
    void build(const assets::Palette& palette);

    const gfx::Texture3D& texture() const { return lut_; }
    const assets::Palette& palette() const { return palette_; }

private:
    PaletteLut() = default;

    gfx::Texture3D lut_;
    gfx::Framebuffer target_;
    gfx::Program program_;
    gfx::Buffer colors_;
    gfx::VertexArray empty_;
    assets::Palette palette_;
};

} // namespace obskur::render
