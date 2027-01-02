#include "gfx/device.hpp"

#include "core/log.hpp"
#include "gfx/capture_info.hpp"
#include "gfx/debug.hpp"
#include "gfx/gl.hpp"
#include "gfx/state.hpp"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <vector>

namespace obskur::gfx {
namespace {

GLenum primitiveEnum(Primitive primitive) {
    switch (primitive) {
    case Primitive::Triangles:
        return GL_TRIANGLES;
    case Primitive::TriangleStrip:
        return GL_TRIANGLE_STRIP;
    case Primitive::Lines:
        return GL_LINES;
    case Primitive::Points:
        return GL_POINTS;
    }
    return GL_TRIANGLES;
}

DrawCounters gDrawCounters;

} // namespace

CaptureInfo captureInfo() {
    const auto str = [](GLenum name) {
        const auto* s = reinterpret_cast<const char*>(glGetString(name));
        return s ? s : "?";
    };
    GLint bits = 0;
    glGetQueryiv(GL_TIME_ELAPSED, GL_QUERY_COUNTER_BITS, &bits);
    return {str(GL_RENDERER), str(GL_VENDOR), str(GL_VERSION), bits};
}

bool init(GlLoader loader) {
    const int version = gladLoadGL(loader);
    if (version == 0) {
        log::error("failed to load OpenGL entry points");
        return false;
    }
    const int major = GLAD_VERSION_MAJOR(version);
    const int minor = GLAD_VERSION_MINOR(version);
    if (major < 3 || (major == 3 && minor < 3)) {
        log::error("OpenGL 3.3 core required, got {}.{}", major, minor);
        return false;
    }

    const auto info = captureInfo();
    log::info("OpenGL {} | {} | {}", info.version, info.renderer, info.vendor);

    state::invalidate(); // a new context: nothing the cache knows holds any more
    // The pixel renderer already does its own world-anchored dithering. GL's default
    // screen-space dither also perturbs data written to normalized G-buffer attachments.
    glDisable(GL_DITHER);
    detail::initDebugOutput();
    return true;
}

void setViewport(glm::ivec2 size) {
    state::setViewport({.pos = {0, 0}, .size = size});
}

void clear(const glm::vec4& color) {
    state::setScissor(std::nullopt);
    state::setClearColor(color);
    glClear(GL_COLOR_BUFFER_BIT);
}

void clearDepth(float depth) {
    state::setScissor(std::nullopt);
    state::setDepthWrite(true); // glClear honours the depth mask
    glClearDepth(static_cast<double>(depth));
    glClear(GL_DEPTH_BUFFER_BIT);
}

void clearBuffer(std::uint32_t drawBuffer, const glm::vec4& color) {
    state::setScissor(std::nullopt);
    const GLfloat value[4] = {color.r, color.g, color.b, color.a};
    glClearBufferfv(GL_COLOR, static_cast<GLint>(drawBuffer), value);
}

void fillRect(glm::ivec2 pos, glm::ivec2 size, const glm::vec4& color, std::uint32_t drawBuffer) {
    if (size.x <= 0 || size.y <= 0) return;
    state::setScissor(IRect{.pos = pos, .size = size});
    const GLfloat value[4] = {color.r, color.g, color.b, color.a};
    glClearBufferfv(GL_COLOR, static_cast<GLint>(drawBuffer), value);
    state::setScissor(std::nullopt);
}

DrawCounters drawCounters() {
    return gDrawCounters;
}

void resetDrawCounters() {
    gDrawCounters = {};
}

void draw(const VertexArray& vao, Primitive primitive, int first, int count, int instanceCount) {
    if (count <= 0 || instanceCount <= 0) return;
    ++gDrawCounters.drawCalls;
    gDrawCounters.instances += static_cast<std::uint64_t>(instanceCount);
    state::bindVertexArray(vao.id());
    if (instanceCount == 1) {
        glDrawArrays(primitiveEnum(primitive), first, count);
    } else {
        glDrawArraysInstanced(primitiveEnum(primitive), first, count, instanceCount);
    }
}

void drawIndexed(const VertexArray& vao, Primitive primitive, int count, std::size_t firstIndex,
                 int instanceCount) {
    assert(vao.indexed());
    if (count <= 0 || instanceCount <= 0) return;
    ++gDrawCounters.drawCalls;
    gDrawCounters.instances += static_cast<std::uint64_t>(instanceCount);
    state::bindVertexArray(vao.id());
    const bool u16 = vao.indexType() == IndexType::U16;
    const GLenum type = u16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
    const std::size_t bytes = firstIndex * (u16 ? 2u : 4u);
    // GL takes the index buffer offset in the pointer argument.
    const void* offset = reinterpret_cast<const void*>(static_cast<std::uintptr_t>(bytes));
    glDrawElementsInstanced(primitiveEnum(primitive), count, type, offset, instanceCount);
}

glm::u8vec4 readPixel(int x, int y) {
    glm::u8vec4 pixel{0, 0, 0, 0};
    state::setPackAlignment(1);
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixel[0]);
    return pixel;
}

assets::Image readImage(glm::ivec2 size) {
    assets::Image image(std::max(size.x, 0), std::max(size.y, 0));
    if (image.empty()) return image;

    std::vector<std::uint8_t> rows(image.pixels.size());
    state::setPackAlignment(1);
    glReadPixels(0, 0, size.x, size.y, GL_RGBA, GL_UNSIGNED_BYTE, rows.data());

    // GL row 0 is the bottom of the framebuffer; image row 0 is the top.
    const std::size_t stride = static_cast<std::size_t>(size.x) * 4;
    for (int y = 0; y < size.y; ++y) {
        const std::size_t src = static_cast<std::size_t>(size.y - 1 - y) * stride;
        std::memcpy(image.pixels.data() + static_cast<std::size_t>(y) * stride, rows.data() + src,
                    stride);
    }
    return image;
}

std::vector<float> readDepth(glm::ivec2 size) {
    const int w = std::max(size.x, 0);
    const int h = std::max(size.y, 0);
    std::vector<float> rows(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
    if (rows.empty()) return rows;
    state::setPackAlignment(4);
    glReadPixels(0, 0, w, h, GL_DEPTH_COMPONENT, GL_FLOAT, rows.data());

    // GL row 0 is the bottom; flip to rows top to bottom.
    std::vector<float> depth(rows.size());
    const auto stride = static_cast<std::size_t>(w);
    for (int y = 0; y < h; ++y) {
        std::memcpy(depth.data() + static_cast<std::size_t>(y) * stride,
                    rows.data() + static_cast<std::size_t>(h - 1 - y) * stride,
                    stride * sizeof(float));
    }
    return depth;
}

} // namespace obskur::gfx
