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

    // Empty when the framebuffer is complete, otherwise why not.
    std::string incompleteReason() const;
    bool complete() const { return incompleteReason().empty(); }

    // Binds it for drawing and reading.
    void bind() const;

    std::uint32_t id() const { return handle_.id(); }
    explicit operator bool() const { return static_cast<bool>(handle_); }

private:
    Handle<ObjectKind::Framebuffer> handle_;
    std::uint32_t colorCount_ = 0;
};

// Binds the window's framebuffer for drawing and reading.
void bindDefaultFramebuffer();

} // namespace obskur::gfx
