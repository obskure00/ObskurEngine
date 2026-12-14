#include "gfx/device.hpp"

#include "core/log.hpp"

#include <glad/gl.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <vector>

namespace obskur::gfx {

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

    const auto str = [](GLenum name) {
        const auto* s = reinterpret_cast<const char*>(glGetString(name));
        return s ? s : "?";
    };
    log::info("OpenGL {} | {} | {}", str(GL_VERSION), str(GL_RENDERER), str(GL_VENDOR));
    return true;
}

void setViewport(glm::ivec2 size) {
    glViewport(0, 0, size.x, size.y);
}

void clear(const glm::vec4& color) {
    glClearColor(color.r, color.g, color.b, color.a);
    glClear(GL_COLOR_BUFFER_BIT);
}

void fillRect(glm::ivec2 pos, glm::ivec2 size, const glm::vec4& color) {
    if (size.x <= 0 || size.y <= 0) return;
    glEnable(GL_SCISSOR_TEST);
    glScissor(pos.x, pos.y, size.x, size.y);
    glClearColor(color.r, color.g, color.b, color.a);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
}

glm::u8vec4 readPixel(int x, int y) {
    glm::u8vec4 pixel{0, 0, 0, 0};
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixel[0]);
    return pixel;
}

assets::Image readImage(glm::ivec2 size) {
    assets::Image image(std::max(size.x, 0), std::max(size.y, 0));
    if (image.empty()) return image;

    std::vector<std::uint8_t> rows(image.pixels.size());
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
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

} // namespace obskur::gfx
