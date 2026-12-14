#include "render/block_prop.hpp"

namespace obskur::render {

glm::ivec2 blockPropImageSize(glm::ivec3 footprint) {
    const int w = footprint.x, d = footprint.y, h = footprint.z;
    return {w + d, (w + d) / 2 + h};
}

BlockSurface blockPropSurfaceAt(glm::ivec3 footprint, glm::ivec2 texel) {
    const float w = float(footprint.x), d = float(footprint.y), h = float(footprint.z);
    // The texel centre relative to the box's top vertex. No centre lies on a surface edge: the
    // tests below compare quarter-pixel values against whole numbers.
    const float dx = float(texel.x) + 0.5f - d;
    const float dy = float(texel.y) + 0.5f;
    // Top (z = h): world offsets u along x and v along y from the north corner.
    const float u = dy + dx / 2, v = dy - dx / 2;
    if (u >= 0 && u < w && v >= 0 && v < d) return BlockSurface::Top;
    // South face (y = d): u along x, depth below the top edge in z.
    const float us = dx + d;
    const float zs = dy - (us + d) / 2;
    if (us >= 0 && us < w && zs >= 0 && zs < h) return BlockSurface::South;
    // East face (x = w): v along y.
    const float ve = w - dx;
    const float ze = dy - (w + ve) / 2;
    if (ve >= 0 && ve < d && ze >= 0 && ze < h) return BlockSurface::East;
    return BlockSurface::None;
}

std::array<assets::Image, 3> splitBlockProp(const assets::Image& image, glm::ivec3 footprint) {
    std::array<assets::Image, 3> out{assets::Image(image.width, image.height),
                                     assets::Image(image.width, image.height),
                                     assets::Image(image.width, image.height)};
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            const BlockSurface s = blockPropSurfaceAt(footprint, {x, y});
            if (s == BlockSurface::None) continue;
            out[static_cast<std::size_t>(s)].set(x, y, image.at(x, y));
        }
    }
    return out;
}

} // namespace obskur::render
