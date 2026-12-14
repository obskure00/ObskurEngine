#include "gfx/device.hpp"

#include "core/log.hpp"

#include <glad/gl.h>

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

glm::u8vec4 readPixel(int x, int y) {
    glm::u8vec4 pixel{0, 0, 0, 0};
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixel[0]);
    return pixel;
}

} // namespace obskur::gfx
