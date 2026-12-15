#include "gfx/state.hpp"

#include "gfx/gl.hpp"

#include <array>
#include <cassert>
#include <cstddef>

namespace obskur::gfx::state {
namespace {

constexpr std::size_t kTargets = 3;

// Every slot is nullopt while unknown (after invalidate), so the next setter always reaches GL.
struct Cache {
    std::optional<std::uint32_t> program;
    std::optional<std::uint32_t> vertexArray;
    std::optional<std::uint32_t> arrayBuffer;
    std::array<std::optional<std::uint32_t>, kMaxUniformBindings> uniformBuffers{};
    std::optional<std::uint32_t> activeUnit;
    std::array<std::array<std::optional<std::uint32_t>, kTargets>, kMaxTextureUnits> textures{};
    std::optional<std::uint32_t> drawFramebuffer;
    std::optional<std::uint32_t> readFramebuffer;
    std::optional<IRect> viewport;
    std::optional<bool> scissorTest;
    std::optional<IRect> scissorRect;
    std::optional<glm::vec4> clearColor;
    std::optional<BlendMode> blend;
    std::optional<bool> depthTest;
    std::optional<bool> depthWrite;
    std::optional<DepthFunc> depthFunc;
    std::optional<int> packAlignment;
    std::optional<int> unpackAlignment;
};

Cache& cache() {
    static Cache c;
    return c;
}

StateCounters& counterStore() {
    static StateCounters c;
    return c;
}

// Sets slot to value through issue() unless it already holds value.
template <class T, class Issue>
void apply(std::optional<T>& slot, const T& value, Issue&& issue) {
    if (slot && *slot == value) {
        ++counterStore().skipped;
        return;
    }
    issue();
    slot = value;
    ++counterStore().issued;
}

void setEnabled(GLenum cap, bool enabled) {
    if (enabled) {
        glEnable(cap);
    } else {
        glDisable(cap);
    }
}

GLenum depthFunc(DepthFunc func) {
    switch (func) {
    case DepthFunc::Less:
        return GL_LESS;
    case DepthFunc::LessEqual:
        return GL_LEQUAL;
    case DepthFunc::Equal:
        return GL_EQUAL;
    case DepthFunc::GreaterEqual:
        return GL_GEQUAL;
    case DepthFunc::Greater:
        return GL_GREATER;
    case DepthFunc::Always:
        return GL_ALWAYS;
    }
    return GL_LESS;
}

void forgetIf(std::optional<std::uint32_t>& slot, std::uint32_t id) {
    if (slot && *slot == id) slot.reset();
}

} // namespace

void invalidate() {
    cache() = Cache{};
}

void bindProgram(std::uint32_t program) {
    apply(cache().program, program, [&] { glUseProgram(program); });
}

void bindVertexArray(std::uint32_t vao) {
    apply(cache().vertexArray, vao, [&] { glBindVertexArray(vao); });
}

void bindArrayBuffer(std::uint32_t buffer) {
    apply(cache().arrayBuffer, buffer, [&] { glBindBuffer(GL_ARRAY_BUFFER, buffer); });
}

void bindUniformBuffer(std::uint32_t binding, std::uint32_t buffer) {
    assert(binding < kMaxUniformBindings);
    apply(cache().uniformBuffers[binding], buffer,
          [&] { glBindBufferBase(GL_UNIFORM_BUFFER, binding, buffer); });
}

void bindTexture(std::uint32_t unit, TextureTarget target, std::uint32_t texture) {
    assert(unit < kMaxTextureUnits);
    Cache& c = cache();
    auto& slot = c.textures[unit][static_cast<std::size_t>(target)];
    if (slot && *slot == texture) {
        ++counterStore().skipped;
        return;
    }
    apply(c.activeUnit, unit, [&] { glActiveTexture(GL_TEXTURE0 + unit); });
    glBindTexture(gl::textureTarget(target), texture);
    slot = texture;
    ++counterStore().issued;
}

void bindFramebuffer(std::uint32_t framebuffer) {
    Cache& c = cache();
    if (c.drawFramebuffer == framebuffer && c.readFramebuffer == framebuffer) {
        ++counterStore().skipped;
        return;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    c.drawFramebuffer = framebuffer;
    c.readFramebuffer = framebuffer;
    ++counterStore().issued;
}

void bindDrawFramebuffer(std::uint32_t framebuffer) {
    apply(cache().drawFramebuffer, framebuffer,
          [&] { glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer); });
}

void bindReadFramebuffer(std::uint32_t framebuffer) {
    apply(cache().readFramebuffer, framebuffer,
          [&] { glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer); });
}

void setViewport(const IRect& rect) {
    apply(cache().viewport, rect,
          [&] { glViewport(rect.pos.x, rect.pos.y, rect.size.x, rect.size.y); });
}

void setScissor(const std::optional<IRect>& rect) {
    Cache& c = cache();
    apply(c.scissorTest, rect.has_value(), [&] { setEnabled(GL_SCISSOR_TEST, rect.has_value()); });
    if (rect) {
        apply(c.scissorRect, *rect,
              [&] { glScissor(rect->pos.x, rect->pos.y, rect->size.x, rect->size.y); });
    }
}

void setClearColor(const glm::vec4& color) {
    apply(cache().clearColor, color, [&] { glClearColor(color.r, color.g, color.b, color.a); });
}

void setBlend(BlendMode mode) {
    apply(cache().blend, mode, [&] {
        if (mode == BlendMode::Off) {
            glDisable(GL_BLEND);
            return;
        }
        glEnable(GL_BLEND);
        glBlendEquation(mode == BlendMode::Min   ? GL_MIN
                        : mode == BlendMode::Max ? GL_MAX
                                                 : GL_FUNC_ADD);
        switch (mode) {
        case BlendMode::Min:
        case BlendMode::Max:
            glBlendFunc(GL_ONE, GL_ONE); // ignored by GL_MIN and GL_MAX
            break;
        case BlendMode::Alpha:
            glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                                GL_ONE_MINUS_SRC_ALPHA);
            break;
        case BlendMode::Premultiplied:
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            break;
        case BlendMode::Additive:
            glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ONE, GL_ONE);
            break;
        case BlendMode::Off:
            break;
        }
    });
}

void setDepthTest(bool enabled) {
    apply(cache().depthTest, enabled, [&] { setEnabled(GL_DEPTH_TEST, enabled); });
}

void setDepthWrite(bool enabled) {
    apply(cache().depthWrite, enabled, [&] { glDepthMask(enabled ? GL_TRUE : GL_FALSE); });
}

void setDepthFunc(DepthFunc func) {
    apply(cache().depthFunc, func, [&] { glDepthFunc(depthFunc(func)); });
}

void setPackAlignment(int alignment) {
    apply(cache().packAlignment, alignment, [&] { glPixelStorei(GL_PACK_ALIGNMENT, alignment); });
}

void setUnpackAlignment(int alignment) {
    apply(cache().unpackAlignment, alignment,
          [&] { glPixelStorei(GL_UNPACK_ALIGNMENT, alignment); });
}

void forget(ObjectKind kind, std::uint32_t id) {
    Cache& c = cache();
    switch (kind) {
    case ObjectKind::Buffer:
        forgetIf(c.arrayBuffer, id);
        for (auto& slot : c.uniformBuffers) forgetIf(slot, id);
        break;
    case ObjectKind::VertexArray:
        forgetIf(c.vertexArray, id);
        break;
    case ObjectKind::Texture:
        for (auto& unit : c.textures) {
            for (auto& slot : unit) forgetIf(slot, id);
        }
        break;
    case ObjectKind::Framebuffer:
        forgetIf(c.drawFramebuffer, id);
        forgetIf(c.readFramebuffer, id);
        break;
    case ObjectKind::Program:
        forgetIf(c.program, id);
        break;
    case ObjectKind::Shader:
        break;
    }
}

StateCounters counters() {
    return counterStore();
}

void resetCounters() {
    counterStore() = {};
}

} // namespace obskur::gfx::state
