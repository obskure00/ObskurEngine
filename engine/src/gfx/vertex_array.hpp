#pragma once

#include "gfx/buffer.hpp"
#include "gfx/handle.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace obskur::gfx {

enum class AttribType : std::uint8_t { F32, I8, U8, I16, U16, I32, U32 };

// One vertex attribute read from a buffer. GLSL 330 inputs use `layout(location = n)`.
struct VertexAttrib {
    std::uint32_t location = 0;
    int components = 4;            // 1–4
    AttribType type = AttribType::F32;
    bool normalized = false;       // integer data read as [0, 1] / [−1, 1] floats
    bool integer = false;          // integer data read as ints (glVertexAttribIPointer, §9.3)
    std::uint32_t stride = 0;      // bytes between vertices; 0 = tightly packed
    std::size_t offset = 0;        // bytes from the start of the buffer
    std::uint32_t divisor = 0;     // 0 per vertex; 1 per instance
};

enum class IndexType : std::uint8_t { U16, U32 };

// A vertex array object: which buffers feed which attributes, plus the index buffer. GL 3.3
// core needs one bound for every draw, even one that reads no attributes.
class VertexArray {
public:
    VertexArray() = default;

    static VertexArray create(std::string_view label = {});

    // The buffer must outlive every draw with this vertex array.
    void setAttribute(const Buffer& buffer, const VertexAttrib& attrib);
    void setIndexBuffer(const Buffer& buffer, IndexType type);

    bool indexed() const { return indexed_; }
    IndexType indexType() const { return indexType_; }
    std::uint32_t id() const { return handle_.id(); }
    explicit operator bool() const { return static_cast<bool>(handle_); }

private:
    Handle<ObjectKind::VertexArray> handle_;
    bool indexed_ = false;
    IndexType indexType_ = IndexType::U16;
};

} // namespace obskur::gfx
