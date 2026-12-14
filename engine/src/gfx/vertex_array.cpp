#include "gfx/vertex_array.hpp"

#include "gfx/debug.hpp"
#include "gfx/gl.hpp"
#include "gfx/state.hpp"

#include <cassert>
#include <cstdint>

namespace obskur::gfx {
namespace {

GLenum attribTypeEnum(AttribType type) {
    switch (type) {
    case AttribType::F32:
        return GL_FLOAT;
    case AttribType::I8:
        return GL_BYTE;
    case AttribType::U8:
        return GL_UNSIGNED_BYTE;
    case AttribType::I16:
        return GL_SHORT;
    case AttribType::U16:
        return GL_UNSIGNED_SHORT;
    case AttribType::I32:
        return GL_INT;
    case AttribType::U32:
        return GL_UNSIGNED_INT;
    }
    return GL_FLOAT;
}

} // namespace

VertexArray VertexArray::create(std::string_view label) {
    GLuint id = 0;
    glGenVertexArrays(1, &id);
    VertexArray vao;
    vao.handle_ = Handle<ObjectKind::VertexArray>(id);
    state::bindVertexArray(id); // the first bind creates the object, so it can be labelled
    setObjectLabel(ObjectKind::VertexArray, id, label);
    return vao;
}

void VertexArray::setAttribute(const Buffer& buffer, const VertexAttrib& a) {
    assert(a.components >= 1 && a.components <= 4);
    assert(!(a.integer && a.type == AttribType::F32));
    state::bindVertexArray(handle_.id());
    state::bindArrayBuffer(buffer.id());
    const auto stride = static_cast<GLsizei>(a.stride);
    // GL takes the buffer offset in the pointer argument.
    const void* offset = reinterpret_cast<const void*>(static_cast<std::uintptr_t>(a.offset));
    if (a.integer) {
        glVertexAttribIPointer(a.location, a.components, attribTypeEnum(a.type), stride, offset);
    } else {
        glVertexAttribPointer(a.location, a.components, attribTypeEnum(a.type),
                              a.normalized ? GL_TRUE : GL_FALSE, stride, offset);
    }
    glVertexAttribDivisor(a.location, a.divisor);
    glEnableVertexAttribArray(a.location);
}

void VertexArray::setIndexBuffer(const Buffer& buffer, IndexType type) {
    // The element array binding is part of the vertex array's state, so it is not cached.
    state::bindVertexArray(handle_.id());
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer.id());
    indexed_ = true;
    indexType_ = type;
}

} // namespace obskur::gfx
