#pragma once

#include "gfx/handle.hpp"
#include "gfx/texture_memory.hpp"

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "sim/assets/image.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace obskur::gfx {

enum class TextureFormat : std::uint8_t {
    RGBA8,   // sRGB-authored texels stored as plain RGBA8 (§9.10); upload: 4 × u8
    R8,      // masks; upload: u8
    RGBA16F, // linear lighting targets (§9.10); upload: 4 × f32
    RG16F,   // the shadow heightfield (§9.8); upload: 2 × f32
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
    TextureGroup group = TextureGroup::Other;
};

// A 2D texture with a single mip level. 3D textures (colour LUTs) come with M7.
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

struct TextureArrayDesc {
    glm::ivec2 size{0, 0}; // every layer's size
    int layers = 1;
    TextureFormat format = TextureFormat::RGBA8;
    TextureFilter filter = TextureFilter::Nearest; // atlas pages are always GL_NEAREST (§9.4)
    std::string_view label;
    TextureGroup group = TextureGroup::Other;
};

// A GL_TEXTURE_2D_ARRAY with a single mip level: atlas pages (§9.4, roadmap M1.3). Shaders read
// it with texelFetch(sampler2DArray, ivec3(x, y, layer), 0).
class TextureArray {
public:
    TextureArray() = default;

    // Creates the array with undefined contents. layers is clamped to maxLayers().
    static TextureArray create(const TextureArrayDesc& desc);

    // Replaces a region of one layer. pos is the region's corner at the lowest texel row; pixels
    // are tightly packed rows in the format's upload type, lowest row first. (The atlas stores
    // image row y at texel row y, so it passes images top row first and samples them that way.)
    void upload(int layer, glm::ivec2 pos, glm::ivec2 size, const void* pixels);

    // Changes the layer count, keeping the contents of the layers both sizes have. The copy runs
    // on the GPU (a framebuffer blit per layer), so nothing is read back. Leaves the
    // framebuffer bindings changed: draws bind their target first anyway.
    void resizeLayers(int layers);

    // Reads one RGBA8 layer back with texel row y as image row y (no flip). For tests and debug
    // views: it stalls the pipeline.
    assets::Image readLayer(int layer) const;

    void bind(std::uint32_t unit) const;

    glm::ivec2 size() const { return size_; }
    int layers() const { return layers_; }
    TextureFormat format() const { return format_; }
    // Bytes of texel storage (RGBA8: 4 per texel).
    std::uint64_t byteSize() const;
    std::uint32_t id() const { return handle_.id(); }
    explicit operator bool() const { return static_cast<bool>(handle_); }

    // GL_MAX_ARRAY_TEXTURE_LAYERS of the current context (at least 256 in GL 3.3).
    static int maxLayers();

private:
    Handle<ObjectKind::Texture> handle_;
    glm::ivec2 size_{0, 0};
    int layers_ = 0;
    TextureFormat format_ = TextureFormat::RGBA8;
    TextureFilter filter_ = TextureFilter::Nearest;
    std::string label_;
    TextureGroup group_ = TextureGroup::Other;
};

struct Texture3DDesc {
    glm::ivec3 size{0, 0, 0};
    TextureFormat format = TextureFormat::RGBA8;
    TextureFilter filter = TextureFilter::Nearest;
    std::string_view label;
    TextureGroup group = TextureGroup::Other;
};

// A GL_TEXTURE_3D with a single mip level, clamped: colour LUTs (§9.11, roadmap M7.1). Render
// into a slice through Framebuffer::attachColorLayer; shaders read it with
// texelFetch(sampler3D, ivec3(x, y, z), 0) or texture().
class Texture3D {
public:
    Texture3D() = default;

    // Creates the texture; pixels (optional) are tightly packed in the format's upload type,
    // x fastest, then y, then z.
    static Texture3D create(const Texture3DDesc& desc, const void* pixels = nullptr);

    // Reads one RGBA8 slice back with texel row y as image row y (no flip). For tests: it
    // stalls the pipeline.
    assets::Image readSlice(int z) const;

    void bind(std::uint32_t unit) const;

    glm::ivec3 size() const { return size_; }
    TextureFormat format() const { return format_; }
    std::uint32_t id() const { return handle_.id(); }
    explicit operator bool() const { return static_cast<bool>(handle_); }

private:
    Handle<ObjectKind::Texture> handle_;
    glm::ivec3 size_{0, 0, 0};
    TextureFormat format_ = TextureFormat::RGBA8;
};

} // namespace obskur::gfx
