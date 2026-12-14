#pragma once

#include "gfx/handle.hpp"
#include "gfx/shader_preprocessor.hpp"

#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace obskur::gfx {

// One stage's complete GLSL plus the file names of its source-string numbers, so compiler
// messages can name files (PreprocessedShader::files).
struct ShaderSource {
    std::string_view source;
    std::span<const std::string> files;
};

// A linked vertex + fragment program. Vertex inputs and fragment outputs use
// `layout(location = n)`; samplers and uniform blocks are bound by name at runtime, since
// GLSL 330 has no `layout(binding = n)` (§9.1).
class Program {
public:
    Program() = default;

    // Compiles and links. Returns nullopt and puts the driver's log, with a legend of source-
    // string numbers, into *error on failure.
    static std::optional<Program> build(std::string_view label, const ShaderSource& vertex,
                                        const ShaderSource& fragment, std::string* error);
    static std::optional<Program> build(std::string_view label, const PreprocessedShader& vertex,
                                        const PreprocessedShader& fragment, std::string* error) {
        return build(label, ShaderSource{vertex.source, vertex.files},
                     ShaderSource{fragment.source, fragment.files}, error);
    }

    void bind() const;

    // -1 when the uniform does not exist or was optimised away; setters ignore -1 as GL does.
    int uniformLocation(std::string_view name) const;

    // These bind the program first.
    void setInt(std::string_view name, int value) const;
    void setFloat(std::string_view name, float value) const;
    void setVec2(std::string_view name, const glm::vec2& value) const;
    void setVec3(std::string_view name, const glm::vec3& value) const;
    void setVec4(std::string_view name, const glm::vec4& value) const;
    void setIVec2(std::string_view name, const glm::ivec2& value) const;
    void setIVec3(std::string_view name, const glm::ivec3& value) const;
    void setIVec4(std::string_view name, const glm::ivec4& value) const;
    void setMat4(std::string_view name, const glm::mat4& value) const;
    // Points a sampler uniform at a texture unit.
    void setSampler(std::string_view name, std::uint32_t unit) const;
    // Points a uniform block at a binding point (see state::bindUniformBuffer). Returns false if
    // the block does not exist.
    bool setUniformBlock(std::string_view name, std::uint32_t binding) const;

    std::uint32_t id() const { return handle_.id(); }
    explicit operator bool() const { return static_cast<bool>(handle_); }

private:
    Handle<ObjectKind::Program> handle_;
};

} // namespace obskur::gfx
