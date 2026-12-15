#pragma once

// The deferred targets and the passes that read them (ARCHITECTURE.md §9.5, §9.6, §9.11,
// roadmap M5.1). Opaque quads and terrain chunks draw into the G-buffer: A (albedo, a = material
// id), N (encoded world normal, a = specular), E (emissive, a = flags) and the depth texture,
// which is the low-resolution output's own so depth read-back and later passes share it. The
// lighting pass fills L (RGBA16F); the composite writes C = decode(A) · L + decode(E) in linear
// space (RGBA16F), and the resolve encodes C to sRGB into the low-resolution target.
//
// The sRGB decode and encode are the exact piecewise curves, and the resolve rounds to the
// nearest 8-bit code, so at neutral light (L = 1, no emissive) every texel survives the round
// trip through RGBA16F unchanged: the neutral-light identity (§9.11, invariant 3).

#include "gfx/framebuffer.hpp"
#include "gfx/program.hpp"
#include "gfx/texture.hpp"
#include "gfx/vertex_array.hpp"
#include "sim/assets/image.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace obskur::render {

// The encoded normal the G-buffer is cleared to and quads write until normal maps arrive (M5.2):
// straight up, (0, 0, 1) · 0.5 + 0.5, no specular.
inline constexpr glm::vec4 kDefaultNormalTexel{0.5f, 0.5f, 1.0f, 0.0f};

// The light of pass 3 (§9.7), linear RGB: hemisphere ambient from groundLight (normal down) to
// skyLight (normal up), plus the sun: sunLight × max((N·sunDirection + wrap) / (1 + wrap), 0).
struct SceneLight {
    glm::vec3 sky{0.0f};
    glm::vec3 ground{0.0f};
    glm::vec3 sunDirection{0.0f, 0.0f, 1.0f};
    glm::vec3 sun{0.0f};
    float wrap = 0.0f;
};

// The G-buffer's material ids (A's alpha, §9.6). Unlit texels take neutral light: the
// background is cleared unlit.
inline constexpr std::uint8_t kMaterialDefault = 0;
inline constexpr std::uint8_t kMaterialUnlit = 255;

class GBuffer {
public:
    // Builds the composite and resolve programs. Needs a current GL 3.3 context.
    static std::unique_ptr<GBuffer> create(std::string* error);

    // Makes the targets `size`, re-creating them when the size or the depth texture changed.
    // depth is the output's depth texture, attached as the G-buffer's depth.
    void ensure(glm::ivec2 size, const gfx::Texture& depth);

    // Binds the G-buffer for drawing and clears it: A to the background colour (unlit), N to the
    // default normal, E to black, depth to 1.
    void beginGeometry(const glm::vec4& background);
    // Fills L with a uniform light (linear RGB): (1, 1, 1) is neutral.
    void fillLight(const glm::vec3& light);
    // Lights L from N: hemisphere ambient and the sun; unlit texels get (1, 1, 1).
    void light(const SceneLight& light);
    // C = decode(A) · L + decode(E).
    void composite();
    // Encodes C to sRGB into the bound draw framebuffer (the low-resolution target), covering
    // the viewport.
    void resolve();

    // Reads a G-buffer colour target back (0 = A, 1 = N, 2 = E): RGBA8, rows top to bottom, as
    // the last frame left it. For tests and the debug views (§9.12).
    assets::Image read(std::uint32_t target) const;

    glm::ivec2 size() const { return albedo_.size(); }
    const gfx::Texture& albedo() const { return albedo_; }
    const gfx::Texture& normal() const { return normal_; }
    const gfx::Texture& emissive() const { return emissive_; }
    const gfx::Texture& light() const { return light_; }
    const gfx::Texture& color() const { return color_; }
    const gfx::Framebuffer& geometryFramebuffer() const { return geometry_; }

    // The built-in source of one of these passes' shaders ("render/composite.frag", ...).
    static std::optional<std::string> builtinShader(std::string_view path);

private:
    GBuffer() = default;

    gfx::Texture albedo_;
    gfx::Texture normal_;
    gfx::Texture emissive_;
    gfx::Texture light_;
    gfx::Texture color_;
    std::uint32_t depthId_ = 0;
    gfx::Framebuffer geometry_;
    gfx::Framebuffer lightTarget_;
    gfx::Framebuffer colorTarget_;
    gfx::VertexArray empty_;
    gfx::Program lighting_;
    gfx::Program composite_;
    gfx::Program resolve_;
};

} // namespace obskur::render
