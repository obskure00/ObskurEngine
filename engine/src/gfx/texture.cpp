#include "gfx/texture.hpp"
#include "core/profile.hpp"

#include "gfx/debug.hpp"
#include "gfx/framebuffer.hpp"
#include "gfx/gl.hpp"
#include "gfx/state.hpp"

#include <algorithm>
#include <cassert>
#include <optional>
#include <string>
#include <utility>

namespace obskur::gfx {
namespace {

#ifdef OBSKUR_TRACY
constexpr char kTexturePool[] = "Texture storage";
#endif

TextureMemory& ledger() {
    static TextureMemory memory{.enabled = OBSKUR_GL_DEBUG != 0, .live = {}};
    return memory;
}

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
    case TextureFormat::RG16F:
        return {GL_RG16F, GL_RG, GL_FLOAT};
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

std::uint64_t bytesPerTexel(TextureFormat format) {
    switch (format) {
    case TextureFormat::RGBA8:
        return 4;
    case TextureFormat::R8:
        return 1;
    case TextureFormat::RGBA16F:
        return 8;
    case TextureFormat::RG16F:
    case TextureFormat::R32F:
    case TextureFormat::Depth24:
    case TextureFormat::Depth32F:
        return 4;
    }
    return 4;
}

void recordTexture(std::uint32_t id, TextureGroup group, std::string_view label, glm::ivec3 extent,
                   TextureFormat format) {
    auto& memory = ledger();
    if (!memory.enabled || !id || extent.x <= 0 || extent.y <= 0 || extent.z <= 0) return;
    if (static_cast<std::size_t>(group) >= kTextureGroups.size()) group = TextureGroup::Other;
    const auto bytes = static_cast<std::uint64_t>(extent.x) * static_cast<std::uint64_t>(extent.y) *
                       static_cast<std::uint64_t>(extent.z) * bytesPerTexel(format);
    const auto inserted =
        memory.live.try_emplace(id, TextureAllocation{group, std::string(label), extent, bytes});
    assert(inserted.second);
    if (!inserted.second) return;
    memory.byGroup[static_cast<std::size_t>(group)] += bytes;
    memory.current += bytes;
#ifdef OBSKUR_TRACY
    // Stable ledger node identifies requested GPU storage, not resident bytes.
    TracyAllocN(&inserted.first->second, bytes, kTexturePool);
#endif
    memory.peak = std::max(memory.peak, memory.current);
}

void setSamplingParameters(GLenum target, TextureFilter filter, TextureWrap wrap) {
    const GLint f = filter == TextureFilter::Nearest ? GL_NEAREST : GL_LINEAR;
    const GLint w = wrap == TextureWrap::Clamp ? GL_CLAMP_TO_EDGE : GL_REPEAT;
    glTexParameteri(target, GL_TEXTURE_MIN_FILTER, f);
    glTexParameteri(target, GL_TEXTURE_MAG_FILTER, f);
    glTexParameteri(target, GL_TEXTURE_WRAP_S, w);
    glTexParameteri(target, GL_TEXTURE_WRAP_T, w);
    // One level only: without this the texture would be incomplete until mipmaps exist.
    glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, 0);
}

} // namespace

const TextureMemory& textureMemory() {
    return ledger();
}

bool setTextureTracking(bool enabled) {
    auto& memory = ledger();
    if (enabled == memory.enabled) return true;
    if (liveObjectCount(ObjectKind::Texture) != 0) return false;
    memory.enabled = enabled;
    memory.peak = 0;
    return true;
}

void resetTexturePeak() {
    ledger().peak = ledger().current;
}

void detail::forgetTexture(std::uint32_t id) {
    auto& memory = ledger();
    if (!memory.enabled) return;
    const auto entry = memory.live.find(id);
    if (entry == memory.live.end()) return;
    memory.current -= entry->second.bytes;
    memory.byGroup[static_cast<std::size_t>(entry->second.group)] -= entry->second.bytes;
#ifdef OBSKUR_TRACY
    TracyFreeN(&entry->second, kTexturePool);
#endif
    memory.live.erase(entry);
}

Texture Texture::create2D(const TextureDesc& desc, const void* pixels) {
    GLuint id = 0;
    glGenTextures(1, &id);
    Texture texture;
    texture.handle_ = Handle<ObjectKind::Texture>(id);
    texture.size_ = desc.size;
    texture.format_ = desc.format;

    state::bindTexture(kUploadUnit, TextureTarget::Tex2D, id);
    setSamplingParameters(GL_TEXTURE_2D, desc.filter, desc.wrap);

    const FormatInfo f = formatInfo(desc.format);
    state::setUnpackAlignment(1);
    glTexImage2D(GL_TEXTURE_2D, 0, f.internal, desc.size.x, desc.size.y, 0, f.format, f.type,
                 pixels);
    setObjectLabel(ObjectKind::Texture, id, desc.label);
    recordTexture(id, desc.group, desc.label, glm::ivec3(desc.size, 1), desc.format);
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

// --- TextureArray ------------------------------------------------------------------------------

TextureArray TextureArray::create(const TextureArrayDesc& desc) {
    GLuint id = 0;
    glGenTextures(1, &id);
    TextureArray texture;
    texture.handle_ = Handle<ObjectKind::Texture>(id);
    texture.size_ = desc.size;
    texture.layers_ = std::clamp(desc.layers, 1, maxLayers());
    texture.format_ = desc.format;
    texture.filter_ = desc.filter;
    texture.label_ = std::string(desc.label);
    texture.group_ = desc.group;

    state::bindTexture(kUploadUnit, TextureTarget::Tex2DArray, id);
    setSamplingParameters(GL_TEXTURE_2D_ARRAY, desc.filter, TextureWrap::Clamp);
    const FormatInfo f = formatInfo(desc.format);
    glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, f.internal, desc.size.x, desc.size.y, texture.layers_, 0,
                 f.format, f.type, nullptr);
    setObjectLabel(ObjectKind::Texture, id, desc.label);
    recordTexture(id, desc.group, desc.label, glm::ivec3(desc.size, texture.layers_), desc.format);
    return texture;
}

void TextureArray::upload(int layer, glm::ivec2 pos, glm::ivec2 size, const void* pixels) {
    if (size.x <= 0 || size.y <= 0) return;
    assert(layer >= 0 && layer < layers_);
    state::bindTexture(kUploadUnit, TextureTarget::Tex2DArray, handle_.id());
    state::setUnpackAlignment(1);
    const FormatInfo f = formatInfo(format_);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, pos.x, pos.y, layer, size.x, size.y, 1, f.format,
                    f.type, pixels);
}

void TextureArray::resizeLayers(int layers) {
    layers = std::clamp(layers, 1, maxLayers());
    if (layers == layers_) return;
    TextureArray next = create({.size = size_,
                                .layers = layers,
                                .format = format_,
                                .filter = filter_,
                                .label = label_,
                                .group = group_});
    const int keep = std::min(layers_, layers);
    if (keep > 0) {
        const DebugGroup group("texture array resize");
        Framebuffer read = Framebuffer::create("texture array copy (read)");
        Framebuffer draw = Framebuffer::create("texture array copy (draw)");
        state::setScissor(std::nullopt); // the scissor test clips blits too
        for (int layer = 0; layer < keep; ++layer) {
            read.attachColorLayer(0, *this, layer);
            draw.attachColorLayer(0, next, layer);
            state::bindReadFramebuffer(read.id());
            state::bindDrawFramebuffer(draw.id());
            glBlitFramebuffer(0, 0, size_.x, size_.y, 0, 0, size_.x, size_.y, GL_COLOR_BUFFER_BIT,
                              GL_NEAREST);
        }
    }
    *this = std::move(next);
}

assets::Image TextureArray::readLayer(int layer) const {
    assert(format_ == TextureFormat::RGBA8);
    assets::Image image(size_.x, size_.y);
    if (image.empty() || layer < 0 || layer >= layers_) return {};
    Framebuffer fb = Framebuffer::create("texture array read-back");
    fb.attachColorLayer(0, *this, layer);
    state::setPackAlignment(1);
    glReadPixels(0, 0, size_.x, size_.y, GL_RGBA, GL_UNSIGNED_BYTE, image.pixels.data());
    return image;
}

void TextureArray::bind(std::uint32_t unit) const {
    state::bindTexture(unit, TextureTarget::Tex2DArray, handle_.id());
}

std::uint64_t TextureArray::byteSize() const {
    return static_cast<std::uint64_t>(size_.x) * static_cast<std::uint64_t>(size_.y) *
           static_cast<std::uint64_t>(layers_) * bytesPerTexel(format_);
}

int TextureArray::maxLayers() {
    GLint layers = 0;
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &layers);
    return std::max(layers, 1);
}

Texture3D Texture3D::create(const Texture3DDesc& desc, const void* pixels) {
    GLuint id = 0;
    glGenTextures(1, &id);
    Texture3D texture;
    texture.handle_ = Handle<ObjectKind::Texture>(id);
    texture.size_ = desc.size;
    texture.format_ = desc.format;
    state::bindTexture(kUploadUnit, TextureTarget::Tex3D, id);
    setSamplingParameters(GL_TEXTURE_3D, desc.filter, TextureWrap::Clamp);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    state::setUnpackAlignment(1);
    const FormatInfo f = formatInfo(desc.format);
    glTexImage3D(GL_TEXTURE_3D, 0, f.internal, desc.size.x, desc.size.y, desc.size.z, 0, f.format,
                 f.type, pixels);
    setObjectLabel(ObjectKind::Texture, id, desc.label);
    recordTexture(id, desc.group, desc.label, desc.size, desc.format);
    return texture;
}

assets::Image Texture3D::readSlice(int z) const {
    assert(format_ == TextureFormat::RGBA8);
    assets::Image image(size_.x, size_.y);
    if (image.empty() || z < 0 || z >= size_.z) return {};
    Framebuffer fb = Framebuffer::create("3D texture read-back");
    fb.attachColorLayer(0, *this, z);
    state::setPackAlignment(1);
    glReadPixels(0, 0, size_.x, size_.y, GL_RGBA, GL_UNSIGNED_BYTE, image.pixels.data());
    return image;
}

void Texture3D::bind(std::uint32_t unit) const {
    state::bindTexture(unit, TextureTarget::Tex3D, handle_.id());
}

} // namespace obskur::gfx
