#include "gfx/handle.hpp"

#include "gfx/gl.hpp"
#include "gfx/state.hpp"
#include "gfx/texture_memory.hpp"

#include <array>
#include <cassert>

namespace obskur::gfx {
namespace {

std::array<std::size_t, kObjectKindCount>& liveCounts() {
    static std::array<std::size_t, kObjectKindCount> counts{};
    return counts;
}

} // namespace

const char* objectKindName(ObjectKind kind) {
    switch (kind) {
    case ObjectKind::Buffer:
        return "buffer";
    case ObjectKind::VertexArray:
        return "vertex array";
    case ObjectKind::Texture:
        return "texture";
    case ObjectKind::Framebuffer:
        return "framebuffer";
    case ObjectKind::Shader:
        return "shader";
    case ObjectKind::Program:
        return "program";
    }
    return "?";
}

std::size_t liveObjectCount(ObjectKind kind) {
    return liveCounts()[static_cast<std::size_t>(kind)];
}

namespace detail {

void countCreated(ObjectKind kind) {
    ++liveCounts()[static_cast<std::size_t>(kind)];
}

void destroyObject(ObjectKind kind, std::uint32_t id) {
    state::forget(kind, id);
    switch (kind) {
    case ObjectKind::Buffer:
        glDeleteBuffers(1, &id);
        break;
    case ObjectKind::VertexArray:
        glDeleteVertexArrays(1, &id);
        break;
    case ObjectKind::Texture:
        detail::forgetTexture(id);
        glDeleteTextures(1, &id);
        break;
    case ObjectKind::Framebuffer:
        glDeleteFramebuffers(1, &id);
        break;
    case ObjectKind::Shader:
        glDeleteShader(id);
        break;
    case ObjectKind::Program:
        glDeleteProgram(id);
        break;
    }
    auto& count = liveCounts()[static_cast<std::size_t>(kind)];
    assert(count > 0);
    --count;
}

} // namespace detail
} // namespace obskur::gfx
