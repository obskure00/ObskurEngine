#pragma once

#include "gfx/handle.hpp"
#include "gfx/texture.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace obskur::gfx {

// GL 3.3 guarantees at least 8 colour attachments; the G-buffer (§9.5) uses up to 4.
inline constexpr std::uint32_t kMaxColorAttachments = 8;

// A framebuffer object: render targets with colour attachments (MRT) and an optional depth
// attachment. Attached textures must outlive it.
class Framebuffer {
public:
    Framebuffer() = default;

    static Framebuffer create(std::string_view label = {});

    // Attaches colour target `index`. Draw buffers cover attachments 0..n−1, so attach them in
    // order.
    void attachColor(std::uint32_t index, const Texture& texture);
    void attachDepth(const Texture& texture);
    // Attaches one layer of a texture array as colour target `index` (atlas page copies and
    // read-back).
    void attachColorLayer(std::uint32_t index, const TextureArray& texture, int layer);
    // Attaches one slice of a 3D texture (LUTs are rendered slice by slice, §9.11).
    void attachColorLayer(std::uint32_t index, const Texture3D& texture, int z);

    // Empty when the framebuffer is complete, otherwise why not.
    std::string incompleteReason() const;
    bool complete() const { return incompleteReason().empty(); }

    // Binds it for drawing and reading.
    void bind() const;
    // Binds it and makes colour target `index` the one reads come from (0 after attachColor).
    void setReadBuffer(std::uint32_t index) const;

    std::uint32_t id() const { return handle_.id(); }
    explicit operator bool() const { return static_cast<bool>(handle_); }

private:
    // Draw buffers cover attachments 0..max(attached, previous)−1; reads come from 0.
    void setDrawBuffers(std::uint32_t attached);

    Handle<ObjectKind::Framebuffer> handle_;
    std::uint32_t colorCount_ = 0;
};

// Binds the window's framebuffer for drawing and reading.
void bindDefaultFramebuffer();

} // namespace obskur::gfx
