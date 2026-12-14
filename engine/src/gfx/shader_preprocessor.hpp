#pragma once

// The engine's GLSL preprocessor (ARCHITECTURE.md §5.1, §6.4): `#include`, variant `#define`s
// and the `#version 330 core` preamble. It is plain text processing with no GL, so it builds as
// its own target (obskur_shader_preprocessor) that the headless unit tests link.
//
// Rules:
// - Shader files never declare `#version`; the preamble supplies it for the chosen target.
// - `#include "path"` is resolved against the shader root, never relative to the including
//   file. Paths use '/' and may not be absolute or contain "." or ".." components.
// - `#pragma once` in a file skips later includes of the same path.
// - Every file gets a GLSL source-string number: 0 for the root, then 1, 2, … in the order of
//   first inclusion. `#line` directives keep compiler messages at the right file and line, and
//   PreprocessedShader::files maps the numbers back to paths.

#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::gfx {

enum class ShaderStage { Vertex, Fragment };

enum class GlslTarget {
    Gl33Core, // `#version 330 core`: every desktop build (D3)
    Gles300,  // `#version 300 es` with highp defaults: a future web build (§5.1)
};

// A variant define: `#define name value`. An empty value defines the name as 1.
struct ShaderDefine {
    std::string name;
    std::string value;
};

struct PreprocessOptions {
    ShaderStage stage = ShaderStage::Vertex;
    GlslTarget target = GlslTarget::Gl33Core;
    std::vector<ShaderDefine> defines;
};

// Returns the contents of a shader file by its root-relative path, or nullopt if it does not
// exist.
using ShaderLoader = std::function<std::optional<std::string>(std::string_view path)>;

struct PreprocessedShader {
    std::string source;              // complete GLSL, ready for glShaderSource
    std::vector<std::string> files;  // GLSL source-string number → root-relative path
};

struct PreprocessResult {
    std::optional<PreprocessedShader> shader;
    std::string error; // "path:line: message" when shader is empty

    bool ok() const { return shader.has_value(); }
};

// Preprocesses the shader at rootPath, loading it and its includes through load.
PreprocessResult preprocessShader(std::string_view rootPath, const ShaderLoader& load,
                                  const PreprocessOptions& options);

// The preamble alone: the `#version` line, target and stage defines, then the variant defines.
// Fails if a define name is not a valid, unreserved GLSL identifier or a value spans lines.
PreprocessResult shaderPreamble(const PreprocessOptions& options);

// A canonical name for a set of variant defines, independent of their order, for caching
// programs per variant: "A=1;B=2" sorted by name. Empty for no defines.
std::string variantKey(std::span<const ShaderDefine> defines);

// A loader that reads root-relative paths from a directory on disk.
ShaderLoader directoryShaderLoader(std::filesystem::path root);

} // namespace obskur::gfx
