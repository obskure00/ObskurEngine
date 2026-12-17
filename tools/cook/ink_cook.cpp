#include "tools/cook/ink_cook.hpp"

#include "core/log.hpp"
#include "tools/cook/aseprite_cook.hpp" // commandLine

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <system_error>

namespace obskur::cook {
namespace {

std::optional<std::string> readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(in), {});
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() &&
           (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return s;
}

bool isInk(const std::filesystem::path& p) {
    return p.extension() == ".ink";
}

} // namespace

std::filesystem::path inkJsonPath(const std::filesystem::path& source) {
    std::filesystem::path out = source;
    out += ".json";
    return out;
}

std::vector<std::string> inkIncludes(std::string_view source) {
    std::vector<std::string> out;
    std::size_t at = 0;
    while (at <= source.size()) {
        const std::size_t end = std::min(source.find('\n', at), source.size());
        const std::string_view line = trim(source.substr(at, end - at));
        if (line.starts_with("INCLUDE ")) {
            const std::string_view file = trim(line.substr(8));
            if (!file.empty()) out.emplace_back(file);
        }
        at = end + 1;
    }
    return out;
}

std::vector<std::filesystem::path> findInkStories(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::is_directory(path, ec)) return {path};
    std::vector<std::filesystem::path> all;
    for (auto it = std::filesystem::recursive_directory_iterator(path, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
        if (it->is_regular_file(ec) && isInk(it->path())) all.push_back(it->path());
    }
    std::set<std::filesystem::path> included;
    for (const auto& file : all) {
        for (const std::string& inc : inkIncludes(readFile(file).value_or(""))) {
            included.insert((file.parent_path() / inc).lexically_normal());
        }
    }
    std::vector<std::filesystem::path> stories;
    for (const auto& file : all) {
        if (!included.contains(file.lexically_normal())) stories.push_back(file);
    }
    std::sort(stories.begin(), stories.end());
    return stories;
}

std::vector<std::string> inklecateArgs(const std::filesystem::path& source,
                                       const std::filesystem::path& output) {
    return {"-o", output.string(), source.string()};
}

bool cookInk(const std::filesystem::path& source, const InkCookOptions& options) {
    const std::filesystem::path committed = inkJsonPath(source);
    std::filesystem::path output = committed;
    std::error_code ec;
    if (options.check) {
        const auto dir = std::filesystem::temp_directory_path() / "obskur_cook" / "ink";
        std::filesystem::create_directories(dir, ec);
        output = dir / committed.filename();
        std::filesystem::remove(output, ec);
    }
    if (std::system(commandLine(options.inklecate, inklecateArgs(source, output)).c_str()) != 0 ||
        !std::filesystem::exists(output, ec)) {
        log::error("cook: '{}' failed compiling {}", options.inklecate, source.string());
        return false;
    }
    if (!options.check) {
        log::info("cook: wrote {}", committed.string());
        return true;
    }
    const auto fresh = readFile(output);
    const auto existing = readFile(committed);
    if (!existing) {
        log::error("cook: {} is not committed", committed.string());
        return false;
    }
    if (fresh != existing) {
        log::error("cook: {} differs from a fresh compile ({})", committed.string(),
                   output.string());
        return false;
    }
    log::info("cook: {} matches", committed.string());
    return true;
}

} // namespace obskur::cook
