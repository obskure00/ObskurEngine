#include "gfx/texture.hpp"

#include "gfx/debug.hpp"
#include "gfx/gl.hpp"
#include "gfx/state.hpp"

namespace obskur::gfx {
namespace {

struct FormatInfo {
    GLint internal;
    GLenum format;
    GLenum type;
};

FormatInfo formatInfo(TextureFormat format) {
    switch (format) {
    case TextureFormat::RGBA8:
        return {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE};
    case TextureFormat::R8:
        return {GL_R8, GL_RED, GL_UNSIGNED_BYTE};
    case TextureFormat::RGBA16F:
        return {GL_RGBA16F, GL_RGBA, GL_FLOAT};
    case TextureFormat::R32F:
        return {GL_R32F, GL_RED, GL_FLOAT};
    case TextureFormat::Depth24:
        return {GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT};
    case TextureFormat::Depth32F:
        return {GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT};
    }
    return {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE};
}

// Uploads and creation use unit 0; draws rebind whatever they sample.
constexpr std::uint32_t kUploadUnit = 0;

} // namespace

Texture Texture::create2D(const TextureDesc& desc, const void* pixels) {
    GLuint id = 0;
    glGenTextures(1, &id);
    Texture texture;
    texture.handle_ = Handle<ObjectKind::Texture>(id);
    texture.size_ = desc.size;
    texture.format_ = desc.format;

    state::bindTexture(kUploadUnit, TextureTarget::Tex2D, id);
    const GLint filter = desc.filter == TextureFilter::Nearest ? GL_NEAREST : GL_LINEAR;
    const GLint wrap = desc.wrap == TextureWrap::Clamp ? GL_CLAMP_TO_EDGE : GL_REPEAT;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    // One level only: without this the texture would be incomplete until mipmaps exist.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);

    const FormatInfo f = formatInfo(desc.format);
    state::setUnpackAlignment(1);
    glTexImage2D(GL_TEXTURE_2D, 0, f.internal, desc.size.x, desc.size.y, 0, f.format, f.type,
                 pixels);
    setObjectLabel(ObjectKind::Texture, id, desc.label);
    return texture;
}

void Texture::upload(glm::ivec2 pos, glm::ivec2 size, const void* pixels) {
    if (size.x <= 0 || size.y <= 0) return;
    state::bindTexture(kUploadUnit, TextureTarget::Tex2D, handle_.id());
    state::setUnpackAlignment(1);
    const FormatInfo f = formatInfo(format_);
    glTexSubImage2D(GL_TEXTURE_2D, 0, pos.x, pos.y, size.x, size.y, f.format, f.type, pixels);
}

void Texture::bind(std::uint32_t unit) const {
    state::bindTexture(unit, TextureTarget::Tex2D, handle_.id());
}

} // namespace obskur::gfx
