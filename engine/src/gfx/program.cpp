#include "gfx/program.hpp"

#include "gfx/debug.hpp"
#include "gfx/gl.hpp"
#include "gfx/state.hpp"

#include <glm/gtc/type_ptr.hpp>

#include <format>

namespace obskur::gfx {
namespace {

std::string infoLog(GLuint object, bool isProgram) {
    GLint length = 0;
    if (isProgram) {
        glGetProgramiv(object, GL_INFO_LOG_LENGTH, &length);
    } else {
        glGetShaderiv(object, GL_INFO_LOG_LENGTH, &length);
    }
    if (length <= 1) return {};
    std::string log(static_cast<std::size_t>(length), '\0');
    GLsizei written = 0;
    if (isProgram) {
        glGetProgramInfoLog(object, length, &written, log.data());
    } else {
        glGetShaderInfoLog(object, length, &written, log.data());
    }
    log.resize(static_cast<std::size_t>(written));
    while (!log.empty() && (log.back() == '\n' || log.back() == '\0')) log.pop_back();
    return log;
}

std::string legend(std::span<const std::string> files) {
    std::string out;
    for (std::size_t i = 0; i < files.size(); ++i) {
        out += std::format("\n  source {} = {}", i, files[i]);
    }
    return out;
}

Handle<ObjectKind::Shader> compile(GLenum stage, std::string_view label, const ShaderSource& src,
                                   std::string* error) {
    Handle<ObjectKind::Shader> shader(glCreateShader(stage));
    const GLchar* text = src.source.data();
    const auto length = static_cast<GLint>(src.source.size());
    glShaderSource(shader.id(), 1, &text, &length);
    glCompileShader(shader.id());

    GLint ok = GL_FALSE;
    glGetShaderiv(shader.id(), GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        if (error) {
            *error = std::format("{} {} shader failed to compile:\n{}{}", label,
                                 stage == GL_VERTEX_SHADER ? "vertex" : "fragment",
                                 infoLog(shader.id(), false), legend(src.files));
        }
        return {};
    }
    setObjectLabel(ObjectKind::Shader, shader.id(), label);
    return shader;
}

} // namespace

std::optional<Program> Program::build(std::string_view label, const ShaderSource& vertex,
                                      const ShaderSource& fragment, std::string* error) {
    const Handle<ObjectKind::Shader> vs = compile(GL_VERTEX_SHADER, label, vertex, error);
    if (!vs) return std::nullopt;
    const Handle<ObjectKind::Shader> fs = compile(GL_FRAGMENT_SHADER, label, fragment, error);
    if (!fs) return std::nullopt;

    Program program;
    program.handle_ = Handle<ObjectKind::Program>(glCreateProgram());
    const GLuint id = program.handle_.id();
    glAttachShader(id, vs.id());
    glAttachShader(id, fs.id());
    glLinkProgram(id);
    glDetachShader(id, vs.id());
    glDetachShader(id, fs.id());

    GLint ok = GL_FALSE;
    glGetProgramiv(id, GL_LINK_STATUS, &ok);
    if (ok != GL_TRUE) {
        if (error) {
            *error = std::format("{} program failed to link:\n{}", label, infoLog(id, true));
        }
        return std::nullopt;
    }
    setObjectLabel(ObjectKind::Program, id, label);
    return program;
}

void Program::bind() const {
    state::bindProgram(handle_.id());
}

int Program::uniformLocation(std::string_view name) const {
    const std::string n(name); // GL wants a terminated string
    return glGetUniformLocation(handle_.id(), n.c_str());
}

void Program::setInt(std::string_view name, int value) const {
    bind();
    glUniform1i(uniformLocation(name), value);
}

void Program::setFloat(std::string_view name, float value) const {
    bind();
    glUniform1f(uniformLocation(name), value);
}

void Program::setVec2(std::string_view name, const glm::vec2& value) const {
    bind();
    glUniform2fv(uniformLocation(name), 1, glm::value_ptr(value));
}

void Program::setVec3(std::string_view name, const glm::vec3& value) const {
    bind();
    glUniform3fv(uniformLocation(name), 1, glm::value_ptr(value));
}

void Program::setVec4(std::string_view name, const glm::vec4& value) const {
    bind();
    glUniform4fv(uniformLocation(name), 1, glm::value_ptr(value));
}

void Program::setIVec2(std::string_view name, const glm::ivec2& value) const {
    bind();
    glUniform2iv(uniformLocation(name), 1, glm::value_ptr(value));
}

void Program::setIVec3(std::string_view name, const glm::ivec3& value) const {
    bind();
    glUniform3iv(uniformLocation(name), 1, glm::value_ptr(value));
}

void Program::setIVec4(std::string_view name, const glm::ivec4& value) const {
    bind();
    glUniform4iv(uniformLocation(name), 1, glm::value_ptr(value));
}

void Program::setMat4(std::string_view name, const glm::mat4& value) const {
    bind();
    glUniformMatrix4fv(uniformLocation(name), 1, GL_FALSE, glm::value_ptr(value));
}

void Program::setSampler(std::string_view name, std::uint32_t unit) const {
    setInt(name, static_cast<int>(unit));
}

bool Program::setUniformBlock(std::string_view name, std::uint32_t binding) const {
    const std::string n(name);
    const GLuint index = glGetUniformBlockIndex(handle_.id(), n.c_str());
    if (index == GL_INVALID_INDEX) return false;
    glUniformBlockBinding(handle_.id(), index, binding);
    return true;
}

} // namespace obskur::gfx
