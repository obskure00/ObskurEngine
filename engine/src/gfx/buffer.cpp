#include "gfx/buffer.hpp"

#include "gfx/debug.hpp"
#include "gfx/gl.hpp"

#include <cassert>

namespace obskur::gfx {
namespace {

GLenum usageEnum(BufferUsage usage) {
    switch (usage) {
    case BufferUsage::Static:
        return GL_STATIC_DRAW;
    case BufferUsage::Dynamic:
        return GL_DYNAMIC_DRAW;
    case BufferUsage::Stream:
        return GL_STREAM_DRAW;
    }
    return GL_STATIC_DRAW;
}

} // namespace

Buffer Buffer::create(std::size_t size, const void* data, BufferUsage usage,
                      std::string_view label) {
    GLuint id = 0;
    glGenBuffers(1, &id);
    Buffer buffer;
    buffer.handle_ = Handle<ObjectKind::Buffer>(id);
    buffer.usage_ = usage;
    buffer.reallocate(size, data); // the first bind creates the object, so it can be labelled
    setObjectLabel(ObjectKind::Buffer, id, label);
    return buffer;
}

void Buffer::upload(std::size_t offset, const void* data, std::size_t size) {
    assert(offset + size <= size_);
    if (size == 0) return;
    glBindBuffer(GL_COPY_WRITE_BUFFER, handle_.id());
    glBufferSubData(GL_COPY_WRITE_BUFFER, static_cast<GLintptr>(offset),
                    static_cast<GLsizeiptr>(size), data);
}

void Buffer::reallocate(std::size_t size, const void* data) {
    glBindBuffer(GL_COPY_WRITE_BUFFER, handle_.id());
    glBufferData(GL_COPY_WRITE_BUFFER, static_cast<GLsizeiptr>(size), data, usageEnum(usage_));
    size_ = size;
}

} // namespace obskur::gfx
