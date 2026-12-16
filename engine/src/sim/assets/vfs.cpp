#include "sim/assets/vfs.hpp"

#include "core/log.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>

namespace obskur::assets {
namespace {

// Splits on '/' and '\\', dropping empty and "." segments.
std::vector<std::string_view> segments(std::string_view path) {
    std::vector<std::string_view> out;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == '/' || path[i] == '\\') {
            const std::string_view part = path.substr(start, i - start);
            if (!part.empty() && part != ".") out.push_back(part);
            start = i + 1;
        }
    }
    return out;
}

std::string join(const std::vector<std::string_view>& parts) {
    std::string out;
    for (const std::string_view part : parts) {
        if (!out.empty()) out += '/';
        out += part;
    }
    return out;
}

bool isAbsolute(std::string_view path) {
    if (path.empty()) return false;
    if (path.front() == '/' || path.front() == '\\') return true;
    return path.size() >= 2 && path[1] == ':'; // a drive letter
}

} // namespace

std::optional<std::string> normalizePath(std::string_view path) {
    if (isAbsolute(path)) return std::nullopt;
    const auto parts = segments(path);
    if (parts.empty()) return std::nullopt;
    for (const std::string_view part : parts) {
        if (part == "..") return std::nullopt;
    }
    return join(parts);
}

std::string parentPath(std::string_view path) {
    auto parts = segments(path);
    if (!parts.empty()) parts.pop_back();
    return join(parts);
}

std::optional<std::string> resolveRelative(std::string_view base, std::string_view relative) {
    if (isAbsolute(relative)) return std::nullopt;
    auto parts = segments(base);
    if (!parts.empty()) parts.pop_back(); // base's file name
    for (const std::string_view part : segments(relative)) {
        if (part == "..") {
            if (parts.empty()) return std::nullopt;
            parts.pop_back();
        } else {
            parts.push_back(part);
        }
    }
    if (parts.empty()) return std::nullopt;
    return join(parts);
}

bool Vfs::mount(const std::filesystem::path& folder) {
    std::error_code ec;
    if (!std::filesystem::is_directory(folder, ec)) {
        log::error("vfs: cannot mount {}: not a folder", folder.string());
        return false;
    }
    mounts_.push_back(folder);
    return true;
}

std::optional<std::filesystem::path> Vfs::resolve(std::string_view path) const {
    const auto normal = normalizePath(path);
    if (!normal) return std::nullopt;
    const std::filesystem::path relative = std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(normal->data()), normal->size()));
    for (auto it = mounts_.rbegin(); it != mounts_.rend(); ++it) {
        std::filesystem::path candidate = *it / relative;
        std::error_code ec;
        if (std::filesystem::is_regular_file(candidate, ec)) return candidate;
    }
    return std::nullopt;
}

std::vector<std::string> Vfs::list(std::string_view folder, std::string_view extension) const {
    std::vector<std::string> out;
    const auto normal = normalizePath(folder);
    if (!normal) return out;
    const std::filesystem::path relative = std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(normal->data()), normal->size()));
    for (const std::filesystem::path& mount : mounts_) {
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(mount / relative, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            const std::u8string name8 = entry.path().filename().u8string();
            const std::string name(reinterpret_cast<const char*>(name8.data()), name8.size());
            if (!extension.empty() && !name.ends_with(extension)) continue;
            out.push_back(*normal + "/" + name);
        }
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

std::optional<std::vector<std::uint8_t>> Vfs::read(std::string_view path) const {
    const auto file = resolve(path);
    if (!file) {
        log::error("vfs: {} not found", path);
        return std::nullopt;
    }
    std::ifstream in(*file, std::ios::binary);
    if (!in) {
        log::error("vfs: cannot open {}", file->string());
        return std::nullopt;
    }
    std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
    if (in.bad()) {
        log::error("vfs: cannot read {}", file->string());
        return std::nullopt;
    }
    return bytes;
}

std::optional<std::string> Vfs::readText(std::string_view path) const {
    auto bytes = read(path);
    if (!bytes) return std::nullopt;
    return std::string(bytes->begin(), bytes->end());
}

std::optional<std::int64_t> Vfs::modifiedTime(std::string_view path) const {
    const auto file = resolve(path);
    if (!file) return std::nullopt;
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(*file, ec);
    if (ec) return std::nullopt;
    return static_cast<std::int64_t>(time.time_since_epoch().count());
}

} // namespace obskur::assets
