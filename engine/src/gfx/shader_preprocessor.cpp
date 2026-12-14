#include "gfx/shader_preprocessor.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <utility>

namespace obskur::gfx {
namespace {

constexpr std::size_t kMaxIncludeDepth = 32;

bool isIdentStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool isIdentChar(char c) {
    return isIdentStart(c) || (c >= '0' && c <= '9');
}

bool isSpace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v';
}

std::string_view trimLeft(std::string_view s) {
    while (!s.empty() && isSpace(s.front())) s.remove_prefix(1);
    return s;
}

std::string_view trim(std::string_view s) {
    s = trimLeft(s);
    while (!s.empty() && isSpace(s.back())) s.remove_suffix(1);
    return s;
}

// Splits a leading identifier off s.
std::string_view takeIdentifier(std::string_view& s) {
    std::size_t n = 0;
    while (n < s.size() && isIdentChar(s[n])) ++n;
    const std::string_view word = s.substr(0, n);
    s.remove_prefix(n);
    return word;
}

bool isIdentifier(std::string_view s) {
    if (s.empty() || !isIdentStart(s.front())) return false;
    return std::all_of(s.begin(), s.end(), isIdentChar);
}

// Root-relative, '/'-separated, no empty, "." or ".." components, not absolute.
bool isValidPath(std::string_view path) {
    if (path.empty() || path.front() == '/') return false;
    if (path.find_first_of("\\:") != std::string_view::npos) return false;
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t end = std::min(path.find('/', start), path.size());
        const std::string_view part = path.substr(start, end - start);
        if (part.empty() || part == "." || part == "..") return false;
        start = end + 1;
    }
    return true;
}

// Advances the block-comment state across one line and returns whether the line ends inside a
// block comment. GLSL has no string literals, so comment markers are never quoted.
bool endsInBlockComment(std::string_view line, bool inBlock) {
    std::size_t i = 0;
    while (i < line.size()) {
        if (inBlock) {
            const std::size_t end = line.find("*/", i);
            if (end == std::string_view::npos) return true;
            inBlock = false;
            i = end + 2;
        } else {
            const std::size_t slash = line.find('/', i);
            if (slash == std::string_view::npos || slash + 1 >= line.size()) return false;
            if (line[slash + 1] == '/') return false;
            if (line[slash + 1] == '*') {
                inBlock = true;
                i = slash + 2;
            } else {
                i = slash + 1;
            }
        }
    }
    return inBlock;
}

class Expander {
public:
    Expander(const ShaderLoader& load, std::string& out) : load_(load), out_(out) {}

    bool expand(const std::string& path, std::string_view source) {
        const std::size_t index = fileIndex(path);
        stack_.push_back(path);
        out_ += std::format("#line 1 {}\n", index);

        bool inBlock = false;
        int lineNo = 0;
        std::size_t pos = 0;
        while (pos < source.size()) {
            const std::size_t newline = source.find('\n', pos);
            const std::size_t end = newline == std::string_view::npos ? source.size() : newline;
            std::string_view line = source.substr(pos, end - pos);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            pos = end + 1;
            ++lineNo;

            const bool startsInBlock = inBlock;
            inBlock = endsInBlockComment(line, inBlock);
            if (!startsInBlock) {
                switch (directive(path, lineNo, line, index)) {
                case Directive::Error:
                    return false;
                case Directive::Handled:
                    continue;
                case Directive::None:
                    break;
                }
            }
            out_ += line;
            out_ += '\n';
        }
        stack_.pop_back();
        return true;
    }

    std::vector<std::string> takeFiles() { return std::move(files_); }
    std::string takeError() { return std::move(error_); }

private:
    enum class Directive { None, Handled, Error };

    Directive directive(const std::string& path, int lineNo, std::string_view line,
                        std::size_t index) {
        std::string_view rest = trimLeft(line);
        if (rest.empty() || rest.front() != '#') return Directive::None;
        rest = trimLeft(rest.substr(1));
        const std::string_view word = takeIdentifier(rest);

        if (word == "version") {
            return fail(path, lineNo,
                        "shaders must not declare #version; the preprocessor adds the preamble");
        }
        if (word == "pragma") {
            std::string_view args = trimLeft(rest);
            if (takeIdentifier(args) != "once" || !trim(args).empty()) return Directive::None;
            if (std::find(once_.begin(), once_.end(), path) == once_.end()) once_.push_back(path);
            out_ += '\n'; // keep the line count
            return Directive::Handled;
        }
        if (word != "include") return Directive::None;

        rest = trimLeft(rest);
        if (rest.empty() || rest.front() != '"') {
            return fail(path, lineNo, "expected #include \"path\"");
        }
        const std::size_t close = rest.find('"', 1);
        if (close == std::string_view::npos) {
            return fail(path, lineNo, "unterminated #include path");
        }
        const std::string target(rest.substr(1, close - 1));
        const std::string_view tail = trim(rest.substr(close + 1));
        if (!tail.empty() && !tail.starts_with("//") && !tail.starts_with("/*")) {
            return fail(path, lineNo, "unexpected text after #include path");
        }
        if (!isValidPath(target)) {
            return fail(path, lineNo,
                        std::format("invalid include path \"{}\": use a root-relative path "
                                    "with '/' and no '.' or '..' components",
                                    target));
        }

        if (std::find(once_.begin(), once_.end(), target) == once_.end()) {
            if (std::find(stack_.begin(), stack_.end(), target) != stack_.end()) {
                std::string chain;
                for (const std::string& f : stack_) chain += f + " -> ";
                return fail(path, lineNo, std::format("include cycle: {}{}", chain, target));
            }
            if (stack_.size() >= kMaxIncludeDepth) {
                return fail(path, lineNo,
                            std::format("includes nested deeper than {}", kMaxIncludeDepth));
            }
            const std::optional<std::string> source = load_(target);
            if (!source) {
                return fail(path, lineNo, std::format("cannot find include \"{}\"", target));
            }
            if (!expand(target, *source)) return Directive::Error;
        }
        // Continue the including file at the next line.
        out_ += std::format("#line {} {}\n", lineNo + 1, index);
        return Directive::Handled;
    }

    Directive fail(std::string_view path, int lineNo, std::string_view message) {
        error_ = std::format("{}:{}: {}", path, lineNo, message);
        return Directive::Error;
    }

    std::size_t fileIndex(const std::string& path) {
        const auto it = std::find(files_.begin(), files_.end(), path);
        if (it != files_.end()) return static_cast<std::size_t>(it - files_.begin());
        files_.push_back(path);
        return files_.size() - 1;
    }

    const ShaderLoader& load_;
    std::string& out_;
    std::vector<std::string> files_;
    std::vector<std::string> stack_;
    std::vector<std::string> once_;
    std::string error_;
};

PreprocessResult failure(std::string message) {
    return {.shader = std::nullopt, .error = std::move(message)};
}

} // namespace

PreprocessResult shaderPreamble(const PreprocessOptions& options) {
    std::string out;
    switch (options.target) {
    case GlslTarget::Gl33Core:
        out += "#version 330 core\n#define OBSKUR_GLSL_330 1\n";
        break;
    case GlslTarget::Gles300:
        out += "#version 300 es\n"
               "precision highp float;\n"
               "precision highp int;\n"
               "precision highp sampler2DArray;\n"
               "precision highp sampler3D;\n"
               "#define OBSKUR_GLSL_ES 1\n";
        break;
    }
    out += options.stage == ShaderStage::Vertex ? "#define OBSKUR_VERTEX 1\n"
                                                : "#define OBSKUR_FRAGMENT 1\n";

    std::vector<std::string_view> seen;
    for (const ShaderDefine& d : options.defines) {
        if (!isIdentifier(d.name)) {
            return failure(std::format("define \"{}\": not a GLSL identifier", d.name));
        }
        if (d.name.starts_with("GL_") || d.name.starts_with("OBSKUR_") ||
            d.name.find("__") != std::string::npos) {
            return failure(std::format(
                "define \"{}\": names starting with GL_ or OBSKUR_ or containing __ are reserved",
                d.name));
        }
        if (d.value.find_first_of("\r\n") != std::string::npos) {
            return failure(std::format("define \"{}\": the value spans lines", d.name));
        }
        if (std::find(seen.begin(), seen.end(), d.name) != seen.end()) {
            return failure(std::format("define \"{}\" given twice", d.name));
        }
        seen.push_back(d.name);
        out += std::format("#define {} {}\n", d.name, d.value.empty() ? "1" : d.value);
    }
    return {.shader = PreprocessedShader{.source = std::move(out), .files = {}}, .error = {}};
}

PreprocessResult preprocessShader(std::string_view rootPath, const ShaderLoader& load,
                                  const PreprocessOptions& options) {
    PreprocessResult result = shaderPreamble(options);
    if (!result.ok()) return result;
    if (!isValidPath(rootPath)) {
        return failure(std::format("invalid shader path \"{}\"", rootPath));
    }
    const std::string root(rootPath);
    const std::optional<std::string> source = load(root);
    if (!source) return failure(std::format("cannot find shader \"{}\"", root));

    std::string& out = result.shader->source;
    Expander expander(load, out);
    if (!expander.expand(root, *source)) return failure(expander.takeError());
    result.shader->files = expander.takeFiles();
    return result;
}

std::string variantKey(std::span<const ShaderDefine> defines) {
    std::vector<const ShaderDefine*> sorted;
    sorted.reserve(defines.size());
    for (const ShaderDefine& d : defines) sorted.push_back(&d);
    std::sort(sorted.begin(), sorted.end(),
              [](const ShaderDefine* a, const ShaderDefine* b) { return a->name < b->name; });
    std::string key;
    for (const ShaderDefine* d : sorted) {
        if (!key.empty()) key += ';';
        key += d->name;
        key += '=';
        key += d->value.empty() ? "1" : d->value;
    }
    return key;
}

ShaderLoader directoryShaderLoader(std::filesystem::path root) {
    return [root = std::move(root)](std::string_view path) -> std::optional<std::string> {
        if (!isValidPath(path)) return std::nullopt;
        std::ifstream file(root / std::filesystem::path(path), std::ios::binary);
        if (!file) return std::nullopt;
        return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    };
}

} // namespace obskur::gfx
