#pragma once

// A CPU reference for depth-tested quads (roadmap M2.2): what the quad batcher should draw, pixel
// for pixel, so render tests can check frames exactly.

#include "app/engine.hpp"
#include "core/projection.hpp"
#include "render/quad.hpp"
#include "sim/assets/image.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace obskur::test {

struct Quad {
    obskur::DebugSprite sprite;
    const assets::Image* image;
    // The sprite's material texels (same size as image): with sprite.depthOffset, alpha − 128 is
    // the depth offset Δ, which adds 2Δ to the nearness (§4.6).
    const assets::Image* material = nullptr;
};

// The CPU reference: quads in submission order, opaque layer first, with a 24-bit depth buffer
// cleared to 1, the test GL_LEQUAL, and depth written by opaque quads only. Depth is the quad's
// plane (with ε and depthBias) at the pixel centre, as the fragment shader computes it.
inline assets::Image referenceFrame(const std::vector<Quad>& quads, glm::ivec2 size,
                                    glm::ivec2 origin, const obskur::DepthRange& range,
                                    glm::u8vec4 clear) {
    assets::Image frame(size.x, size.y, clear);
    std::vector<std::uint32_t> depth(std::size_t(size.x) * std::size_t(size.y), 0xFFFFFFu);
    for (render::Layer layer : {render::Layer::Opaque, render::Layer::Overlay}) {
        for (const Quad& q : quads) {
            const obskur::DebugSprite& s = q.sprite;
            if (s.layer != layer) continue;
            obskur::render::QuadInstance instance{};
            obskur::render::setNearness(instance, s.plane, s.kind, s.depthBias);
            const obskur::NearnessPlane plane = obskur::render::nearnessPlane(instance);
            for (int y = 0; y < q.image->height; ++y) {
                for (int x = 0; x < q.image->width; ++x) {
                    const glm::ivec2 p = s.pos - origin + glm::ivec2(x, y);
                    if (p.x < 0 || p.y < 0 || p.x >= size.x || p.y >= size.y) continue;
                    const glm::u8vec4 t = q.image->at(x, y);
                    if (!obskur::assets::isOpaque(t)) continue;
                    const glm::vec2 centre = glm::vec2(origin + p) + 0.5f;
                    float n = plane.at(centre);
                    if (s.depthOffset && q.material != nullptr) {
                        n += 2.0f * float(int(q.material->at(x, y).a) - 128);
                    }
                    const float d = std::clamp(obskur::depthFromNearness(n, range), 0.0f, 1.0f);
                    const auto stored = std::uint32_t(std::lround(double(d) * 16777215.0));
                    std::uint32_t& z =
                        depth[std::size_t(p.y) * std::size_t(size.x) + std::size_t(p.x)];
                    if (stored > z) continue;
                    if (layer == render::Layer::Opaque) z = stored;
                    frame.set(p.x, p.y, t);
                }
            }
        }
    }
    return frame;
}

} // namespace obskur::test
