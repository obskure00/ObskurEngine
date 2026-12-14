#pragma once

#include "gfx/handle.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace obskur::gfx {

enum class BufferUsage : std::uint8_t {
    Static,  // written once (chunk geometry, fullscreen triangles)
    Dynamic, // rewritten now and then (persistent grow-only instance buffers)
    Stream,  // rewritten every frame
};

// A GL buffer object: vertex, index, instance or uniform data. Uploads go through
// GL_COPY_WRITE_BUFFER, so they never disturb the bindings a draw relies on.
class Buffer {
public:
    Buffer() = default;

    // Creates a buffer of size bytes, filled from data when it is not null.
    static Buffer create(std::size_t size, const void* data, BufferUsage usage,
                         std::string_view label = {});

    template <class T>
    static Buffer create(std::span<const T> data, BufferUsage usage, std::string_view label = {}) {
        return create(data.size_bytes(), data.data(), usage, label);
    }

    // Writes size bytes at offset. The range must lie inside the buffer.
    void upload(std::size_t offset, const void* data, std::size_t size);

    // Gives the buffer new storage of size bytes (filled from data when it is not null). The old
    // contents are dropped; the driver can orphan them instead of waiting for pending draws.
    void reallocate(std::size_t size, const void* data);

    std::size_t size() const { return size_; }
    std::uint32_t id() const { return handle_.id(); }
    explicit operator bool() const { return static_cast<bool>(handle_); }

private:
    Handle<ObjectKind::Buffer> handle_;
    std::size_t size_ = 0;
    BufferUsage usage_ = BufferUsage::Static;
};

} // namespace obskur::gfx
