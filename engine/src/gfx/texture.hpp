#pragma once

#include "gfx/handle.hpp"

#include <glm/vec2.hpp>

#include <cstdint>
#include <string_view>

namespace obskur::gfx {

enum class TextureFormat : std::uint8_t {
    RGBA8,   // sRGB-authored texels stored as plain RGBA8 (§9.10); upload: 4 × u8
    R8,      // masks; upload: u8
    RGBA16F, // linear lighting targets (§9.10); upload: 4 × f32
    R32F,    // upload: f32
    Depth24, // upload: u32
    Depth32F // upload: f32
};

enum class TextureFilter : std::uint8_t { Nearest, Linear };
enum class TextureWrap : std::uint8_t { Clamp, Repeat };

struct TextureDesc {
    glm::ivec2 size{0, 0};
    TextureFormat format = TextureFormat::RGBA8;
    TextureFilter filter = TextureFilter::Nearest; // §3: pixel art samples GL_NEAREST
    TextureWrap wrap = TextureWrap::Clamp;
    std::string_view label;
};

// A 2D texture with a single mip level. Texture arrays (atlas pages) and 3D textures (colour
// LUTs) come with the steps that first need them (M1.3, M7).
class Texture {
public:
    Texture() = default;

    // Creates the texture, filled from pixels (rows bottom to top, tightly packed, in the
    // format's upload type) or left undefined when pixels is null.
    static Texture create2D(const TextureDesc& desc, const void* pixels = nullptr);

    // Replaces a region. pos is the bottom-left corner; pixels as in create2D.
    void upload(glm::ivec2 pos, glm::ivec2 size, const void* pixels);

    // Binds the texture to a texture unit for sampling.
    void bind(std::uint32_t unit) const;

    glm::ivec2 size() const { return size_; }
    TextureFormat format() const { return format_; }
    std::uint32_t id() const { return handle_.id(); }
    explicit operator bool() const { return static_cast<bool>(handle_); }

private:
    Handle<ObjectKind::Texture> handle_;
    glm::ivec2 size_{0, 0};
    TextureFormat format_ = TextureFormat::RGBA8;
};

} // namespace obskur::gfx
