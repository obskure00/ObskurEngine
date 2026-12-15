#include "gfx/framebuffer.hpp"

#include "gfx/debug.hpp"
#include "gfx/gl.hpp"
#include "gfx/state.hpp"

#include <array>
#include <cassert>
#include <format>

namespace obskur::gfx {

Framebuffer Framebuffer::create(std::string_view label) {
    GLuint id = 0;
    glGenFramebuffers(1, &id);
    Framebuffer fb;
    fb.handle_ = Handle<ObjectKind::Framebuffer>(id);
    state::bindFramebuffer(id); // the first bind creates the object, so it can be labelled
    // No colour targets until one is attached, so a depth-only framebuffer is complete.
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    setObjectLabel(ObjectKind::Framebuffer, id, label);
    return fb;
}

void Framebuffer::attachColor(std::uint32_t index, const Texture& texture) {
    assert(index < kMaxColorAttachments);
    state::bindFramebuffer(handle_.id());
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + index, GL_TEXTURE_2D,
                           texture.id(), 0);
    setDrawBuffers(index);
}

void Framebuffer::setDrawBuffers(std::uint32_t attached) {
    if (attached + 1 > colorCount_) colorCount_ = attached + 1;
    std::array<GLenum, kMaxColorAttachments> buffers{};
    for (std::uint32_t i = 0; i < colorCount_; ++i) buffers[i] = GL_COLOR_ATTACHMENT0 + i;
    glDrawBuffers(static_cast<GLsizei>(colorCount_), buffers.data());
    glReadBuffer(GL_COLOR_ATTACHMENT0);
}

void Framebuffer::attachColorLayer(std::uint32_t index, const TextureArray& texture, int layer) {
    assert(index < kMaxColorAttachments);
    state::bindFramebuffer(handle_.id());
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + index, texture.id(), 0, layer);
    setDrawBuffers(index);
}

void Framebuffer::attachColorLayer(std::uint32_t index, const Texture3D& texture, int z) {
    assert(index < kMaxColorAttachments);
    state::bindFramebuffer(handle_.id());
    glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + index, texture.id(), 0, z);
    setDrawBuffers(index);
}

void Framebuffer::attachDepth(const Texture& texture) {
    state::bindFramebuffer(handle_.id());
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, texture.id(), 0);
}

std::string Framebuffer::incompleteReason() const {
    state::bindFramebuffer(handle_.id());
    const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    switch (status) {
    case GL_FRAMEBUFFER_COMPLETE:
        return {};
    case GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT:
        return "incomplete attachment";
    case GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT:
        return "no attachments";
    case GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER:
        return "draw buffer without attachment";
    case GL_FRAMEBUFFER_INCOMPLETE_READ_BUFFER:
        return "read buffer without attachment";
    case GL_FRAMEBUFFER_UNSUPPORTED:
        return "unsupported combination of formats";
    case GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE:
        return "mismatched multisampling";
    default:
        return std::format("status 0x{:x}", status);
    }
}

void Framebuffer::bind() const {
    state::bindFramebuffer(handle_.id());
}

void Framebuffer::setReadBuffer(std::uint32_t index) const {
    assert(index < kMaxColorAttachments);
    state::bindFramebuffer(handle_.id());
    glReadBuffer(GL_COLOR_ATTACHMENT0 + index);
}

void bindDefaultFramebuffer() {
    state::bindFramebuffer(0);
}

} // namespace obskur::gfx
