#include "gfx/debug.hpp"

#include "core/log.hpp"
#include "gfx/gl.hpp"

#include <algorithm>

namespace obskur::gfx {
namespace {

bool gEnabled = false;
DebugCounters gCounters;

// Debug-group and label lengths are limited by GL_MAX_LABEL_LENGTH (at least 256).
constexpr std::size_t kMaxLabel = 255;

GLsizei labelLength(std::string_view s) {
    return static_cast<GLsizei>(std::min(s.size(), kMaxLabel));
}

const char* sourceName(GLenum source) {
    switch (source) {
    case GL_DEBUG_SOURCE_API:
        return "api";
    case GL_DEBUG_SOURCE_WINDOW_SYSTEM:
        return "window-system";
    case GL_DEBUG_SOURCE_SHADER_COMPILER:
        return "shader-compiler";
    case GL_DEBUG_SOURCE_THIRD_PARTY:
        return "third-party";
    case GL_DEBUG_SOURCE_APPLICATION:
        return "application";
    default:
        return "other";
    }
}

const char* typeName(GLenum type) {
    switch (type) {
    case GL_DEBUG_TYPE_ERROR:
        return "error";
    case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR:
        return "deprecated";
    case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR:
        return "undefined-behaviour";
    case GL_DEBUG_TYPE_PORTABILITY:
        return "portability";
    case GL_DEBUG_TYPE_PERFORMANCE:
        return "performance";
    case GL_DEBUG_TYPE_MARKER:
        return "marker";
    default:
        return "other";
    }
}

[[maybe_unused]] void GLAD_API_PTR onDebugMessage(GLenum source, GLenum type, GLuint id,
                                                  GLenum severity, GLsizei length,
                                                  const GLchar* message, const void* /*user*/) {
    if (severity == GL_DEBUG_SEVERITY_NOTIFICATION) return;
    if (type == GL_DEBUG_TYPE_PUSH_GROUP || type == GL_DEBUG_TYPE_POP_GROUP) return;
    // Program::build reports compile and link failures itself, with file names.
    if (source == GL_DEBUG_SOURCE_SHADER_COMPILER) return;

    const std::string_view text = length >= 0
                                      ? std::string_view(message, static_cast<std::size_t>(length))
                                      : std::string_view(message);
    ++gCounters.messages;
    if (type == GL_DEBUG_TYPE_ERROR) {
        ++gCounters.errors;
        log::error("GL {} {} {}: {}", sourceName(source), typeName(type), id, text);
    } else if (severity == GL_DEBUG_SEVERITY_HIGH || severity == GL_DEBUG_SEVERITY_MEDIUM) {
        ++gCounters.warnings;
        log::warn("GL {} {} {}: {}", sourceName(source), typeName(type), id, text);
    } else {
        log::info("GL {} {} {}: {}", sourceName(source), typeName(type), id, text);
    }
}

GLenum labelNamespace(ObjectKind kind) {
    switch (kind) {
    case ObjectKind::Buffer:
        return GL_BUFFER;
    case ObjectKind::VertexArray:
        return GL_VERTEX_ARRAY;
    case ObjectKind::Texture:
        return GL_TEXTURE;
    case ObjectKind::Framebuffer:
        return GL_FRAMEBUFFER;
    case ObjectKind::Shader:
        return GL_SHADER;
    case ObjectKind::Program:
        return GL_PROGRAM;
    }
    return GL_BUFFER;
}

} // namespace

bool debugOutputEnabled() {
    return gEnabled;
}

DebugCounters debugCounters() {
    return gCounters;
}

void resetDebugCounters() {
    gCounters = {};
}

void setObjectLabel(ObjectKind kind, std::uint32_t id, std::string_view label) {
    if (!gEnabled || id == 0 || label.empty()) return;
    glObjectLabel(labelNamespace(kind), id, labelLength(label), label.data());
}

std::string objectLabel(ObjectKind kind, std::uint32_t id) {
    if (!gEnabled || id == 0) return {};
    std::string label(kMaxLabel + 1, '\0');
    GLsizei length = 0;
    glGetObjectLabel(labelNamespace(kind), id, static_cast<GLsizei>(label.size()), &length,
                     label.data());
    label.resize(static_cast<std::size_t>(std::max(length, 0)));
    return label;
}

void insertDebugMessage(std::string_view text, bool asError) {
    if (!gEnabled) return;
    glDebugMessageInsert(GL_DEBUG_SOURCE_APPLICATION,
                         asError ? GL_DEBUG_TYPE_ERROR : GL_DEBUG_TYPE_MARKER, 0,
                         asError ? GL_DEBUG_SEVERITY_HIGH : GL_DEBUG_SEVERITY_MEDIUM,
                         labelLength(text), text.data());
}

DebugGroup::DebugGroup(std::string_view name) {
    if (!gEnabled) return;
    glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, labelLength(name), name.data());
    pushed_ = true;
}

DebugGroup::~DebugGroup() {
    if (pushed_ && gEnabled) glPopDebugGroup();
}

namespace detail {

void initDebugOutput() {
    gEnabled = false;
    if constexpr (kGlDebugBuild) {
        if (!GLAD_GL_KHR_debug) {
            log::info("GL debug output unavailable (no KHR_debug)");
            return;
        }
        glEnable(GL_DEBUG_OUTPUT);
        // Synchronous: the callback runs inside the offending call, so a breakpoint there shows
        // the caller.
        glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
        glDebugMessageCallback(&onDebugMessage, nullptr);
        glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE, 0, nullptr, GL_TRUE);
        glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DEBUG_SEVERITY_NOTIFICATION, 0,
                              nullptr, GL_FALSE);
        gEnabled = true;
        log::info("GL debug output enabled (KHR_debug)");
    }
}

} // namespace detail
} // namespace obskur::gfx
