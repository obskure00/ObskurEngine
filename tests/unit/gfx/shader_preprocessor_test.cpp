// The gfx shader preprocessor (roadmap M1.1): `#include`, variant `#define`s and the
// `#version 330 core` preamble. Plain text processing, so it runs headless.

#include "gfx/shader_preprocessor.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace {

using obskur::gfx::directoryShaderLoader;
using obskur::gfx::GlslTarget;
using obskur::gfx::PreprocessOptions;
using obskur::gfx::preprocessShader;
using obskur::gfx::ShaderDefine;
using obskur::gfx::ShaderLoader;
using obskur::gfx::ShaderStage;
using obskur::gfx::variantKey;

ShaderLoader mapLoader(std::map<std::string, std::string> files) {
    return [files = std::move(files)](std::string_view path) -> std::optional<std::string> {
        const auto it = files.find(std::string(path));
        if (it == files.end()) return std::nullopt;
        return it->second;
    };
}

std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> out;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t end = text.find('\n', pos);
        out.push_back(text.substr(pos, end - pos));
        if (end == std::string::npos) break;
        pos = end + 1;
    }
    return out;
}

// The lines after the preamble's "#line 1 0".
std::vector<std::string> body(const std::string& text) {
    const std::vector<std::string> all = lines(text);
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (all[i] == "#line 1 0") return {all.begin() + static_cast<std::ptrdiff_t>(i), all.end()};
    }
    FAIL("no #line 1 0 in output");
    return {};
}

} // namespace

TEST_CASE("the preamble declares GLSL 330 core, the stage and the variant defines in order") {
    const auto result =
        preprocessShader("main.glsl", mapLoader({{"main.glsl", "void main() {}\n"}}),
                         {.stage = ShaderStage::Fragment,
                          .target = GlslTarget::Gl33Core,
                          .defines = {{"SWAY", ""}, {"LIGHTS", "8"}}});
    REQUIRE_MESSAGE(result.ok(), result.error);
    const std::vector<std::string> out = lines(result.shader->source);
    REQUIRE(out.size() >= 6);
    CHECK(out[0] == "#version 330 core");
    CHECK(out[1] == "#define OBSKUR_GLSL_330 1");
    CHECK(out[2] == "#define OBSKUR_FRAGMENT 1");
    CHECK(out[3] == "#define SWAY 1");
    CHECK(out[4] == "#define LIGHTS 8");
    CHECK(out[5] == "#line 1 0");
    CHECK(out[6] == "void main() {}");
    CHECK(result.shader->files == std::vector<std::string>{"main.glsl"});
}

TEST_CASE("the ES 3.00 preamble swaps the version and sets highp defaults") {
    const auto result = preprocessShader(
        "a.glsl", mapLoader({{"a.glsl", "x\n"}}),
        {.stage = ShaderStage::Vertex, .target = GlslTarget::Gles300, .defines = {}});
    REQUIRE(result.ok());
    const std::vector<std::string> out = lines(result.shader->source);
    CHECK(out[0] == "#version 300 es");
    CHECK(out[1] == "precision highp float;");
    const std::string& src = result.shader->source;
    CHECK(src.find("#define OBSKUR_GLSL_ES 1\n") != std::string::npos);
    CHECK(src.find("#define OBSKUR_VERTEX 1\n") != std::string::npos);
    CHECK(src.find("330") == std::string::npos);
}

TEST_CASE("#include splices files with #line directives that keep file and line numbers") {
    const auto result = preprocessShader(
        "passes/sprite.glsl",
        mapLoader({
            {"passes/sprite.glsl", "// sprite\n#include \"common/bayer.glsl\"\nvoid main() {}\n"},
            {"common/bayer.glsl", "float bayer() {\n  return 0.0;\n}\n"},
        }),
        {});
    REQUIRE_MESSAGE(result.ok(), result.error);
    CHECK(body(result.shader->source) == std::vector<std::string>{
                                             "#line 1 0",
                                             "// sprite",
                                             "#line 1 1",
                                             "float bayer() {",
                                             "  return 0.0;",
                                             "}",
                                             "#line 3 0",
                                             "void main() {}",
                                         });
    CHECK(result.shader->files ==
          std::vector<std::string>{"passes/sprite.glsl", "common/bayer.glsl"});
}

TEST_CASE("nested includes resolve against the shader root and number files by first use") {
    const auto result = preprocessShader("main.glsl",
                                         mapLoader({
                                             {"main.glsl", "#include \"a/one.glsl\"\nM\n"},
                                             {"a/one.glsl", "#include \"b/two.glsl\"\nONE\n"},
                                             {"b/two.glsl", "TWO\n"},
                                         }),
                                         {});
    REQUIRE_MESSAGE(result.ok(), result.error);
    CHECK(body(result.shader->source) == std::vector<std::string>{
                                             "#line 1 0",
                                             "#line 1 1",
                                             "#line 1 2",
                                             "TWO",
                                             "#line 2 1",
                                             "ONE",
                                             "#line 2 0",
                                             "M",
                                         });
    CHECK(result.shader->files ==
          std::vector<std::string>{"main.glsl", "a/one.glsl", "b/two.glsl"});
}

TEST_CASE("#pragma once includes a file once; without it a file is included each time") {
    const std::map<std::string, std::string> files{
        {"once.glsl", "#pragma once\nONCE\n"},
        {"twice.glsl", "TWICE\n"},
        {"main.glsl", "#include \"once.glsl\"\n#include \"once.glsl\"\n"
                      "#include \"twice.glsl\"\n#include \"twice.glsl\"\n"},
    };
    const auto result = preprocessShader("main.glsl", mapLoader(files), {});
    REQUIRE_MESSAGE(result.ok(), result.error);
    const std::string& src = result.shader->source;
    const auto count = [&](const std::string& needle) {
        int n = 0;
        for (std::size_t p = src.find(needle); p != std::string::npos;
             p = src.find(needle, p + 1)) {
            ++n;
        }
        return n;
    };
    CHECK(count("ONCE\n") == 1);
    CHECK(count("TWICE\n") == 2);
    CHECK(count("#pragma") == 0);
    // A file keeps one source-string number however often it is included.
    CHECK(result.shader->files.size() == 3);
}

TEST_CASE("includes in comments are ignored") {
    const auto result = preprocessShader(
        "main.glsl",
        mapLoader({{"main.glsl", "// #include \"missing.glsl\"\n/*\n#include \"missing.glsl\"\n*/\n"
                                 "/* one-line */ #include_not \"x\"\nok\n"}}),
        {});
    REQUIRE_MESSAGE(result.ok(), result.error);
    CHECK(result.shader->files.size() == 1);
    CHECK(result.shader->source.find("#include \"missing.glsl\"") != std::string::npos);
}

TEST_CASE("CRLF line endings are accepted and normalised") {
    const auto result = preprocessShader(
        "main.glsl",
        mapLoader({{"main.glsl", "A\r\n#include \"b.glsl\"\r\nC\r\n"}, {"b.glsl", "B\r\n"}}), {});
    REQUIRE_MESSAGE(result.ok(), result.error);
    CHECK(body(result.shader->source) ==
          std::vector<std::string>{"#line 1 0", "A", "#line 1 1", "B", "#line 3 0", "C"});
}

TEST_CASE("preprocessor errors name the file and line") {
    const auto run = [](std::map<std::string, std::string> files) {
        const auto result = preprocessShader("main.glsl", mapLoader(std::move(files)), {});
        CHECK_FALSE(result.ok());
        return result.error;
    };

    CHECK(run({{"main.glsl", "A\n#include \"nope.glsl\"\n"}}) ==
          "main.glsl:2: cannot find include \"nope.glsl\"");
    CHECK(run({{"main.glsl", "#version 330 core\n"}}) ==
          "main.glsl:1: shaders must not declare #version; the preprocessor adds the preamble");
    CHECK(run({{"main.glsl", "#include <a.glsl>\n"}}) == "main.glsl:1: expected #include \"path\"");
    CHECK(run({{"main.glsl", "#include \"a.glsl\n"}}) == "main.glsl:1: unterminated #include path");
    CHECK(run({{"main.glsl", "#include \"a.glsl\" x\n"}, {"a.glsl", ""}}) ==
          "main.glsl:1: unexpected text after #include path");
    CHECK(run({{"main.glsl", "\n\n  #  include \"x.glsl\"\n"}, {"x.glsl", "#version 100\n"}}) ==
          "x.glsl:1: shaders must not declare #version; the preprocessor adds the preamble");

    for (const char* bad :
         {"../up.glsl", "/abs.glsl", "a/./b.glsl", "a//b.glsl", "a\\\\b.glsl", "C:/x.glsl", ""}) {
        CAPTURE(bad);
        const std::string error = run({{"main.glsl", std::string("#include \"") + bad + "\"\n"}});
        CHECK(error.starts_with("main.glsl:1: invalid include path"));
    }

    CHECK_FALSE(preprocessShader("missing.glsl", mapLoader({}), {}).ok());
    CHECK_FALSE(preprocessShader("../main.glsl", mapLoader({}), {}).ok());
}

TEST_CASE("include cycles are reported with the chain") {
    const auto result = preprocessShader("a.glsl",
                                         mapLoader({
                                             {"a.glsl", "#include \"b.glsl\"\n"},
                                             {"b.glsl", "\n#include \"a.glsl\"\n"},
                                         }),
                                         {});
    REQUIRE_FALSE(result.ok());
    CHECK(result.error == "b.glsl:2: include cycle: a.glsl -> b.glsl -> a.glsl");

    const auto self =
        preprocessShader("a.glsl", mapLoader({{"a.glsl", "#include \"a.glsl\"\n"}}), {});
    CHECK(self.error == "a.glsl:1: include cycle: a.glsl -> a.glsl");
}

TEST_CASE("variant defines must be valid, unreserved and unique") {
    const auto loader = mapLoader({{"m.glsl", ""}});
    const auto error = [&](std::vector<ShaderDefine> defines) {
        const auto result =
            preprocessShader("m.glsl", loader, PreprocessOptions{.defines = std::move(defines)});
        CHECK_FALSE(result.ok());
        return result.error;
    };
    CHECK(error({{"9LIVES", ""}}) == "define \"9LIVES\": not a GLSL identifier");
    CHECK(error({{"A-B", ""}}) == "define \"A-B\": not a GLSL identifier");
    CHECK(error({{"", ""}}) == "define \"\": not a GLSL identifier");
    CHECK(error({{"GL_FOO", ""}}).find("reserved") != std::string::npos);
    CHECK(error({{"OBSKUR_VERTEX", ""}}).find("reserved") != std::string::npos);
    CHECK(error({{"A__B", ""}}).find("reserved") != std::string::npos);
    CHECK(error({{"A", "1\n#define B 2"}}) == "define \"A\": the value spans lines");
    CHECK(error({{"A", "1"}, {"A", "2"}}) == "define \"A\" given twice");
}

TEST_CASE("variantKey names a define set independently of order") {
    const std::vector<ShaderDefine> a{{"SWAY", ""}, {"LIGHTS", "8"}};
    const std::vector<ShaderDefine> b{{"LIGHTS", "8"}, {"SWAY", "1"}};
    CHECK(variantKey(a) == "LIGHTS=8;SWAY=1");
    CHECK(variantKey(a) == variantKey(b));
    CHECK(variantKey({}) == "");
}

TEST_CASE("directoryShaderLoader reads root-relative files from disk") {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "obskur_shader_preprocessor_test";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "common");
    std::ofstream(root / "main.glsl", std::ios::binary) << "#include \"common/x.glsl\"\nMAIN\n";
    std::ofstream(root / "common" / "x.glsl", std::ios::binary) << "X\n";

    const ShaderLoader load = directoryShaderLoader(root);
    CHECK(load("common/x.glsl") == std::optional<std::string>("X\n"));
    CHECK_FALSE(load("nope.glsl").has_value());
    CHECK_FALSE(load("common").has_value());
    CHECK_FALSE(load("../obskur_shader_preprocessor_test/main.glsl").has_value());

    const auto result = preprocessShader("main.glsl", load, {});
    REQUIRE_MESSAGE(result.ok(), result.error);
    CHECK(body(result.shader->source) ==
          std::vector<std::string>{"#line 1 0", "#line 1 1", "X", "#line 2 0", "MAIN"});
    std::filesystem::remove_all(root);
}
