#include "editor/map_session.hpp"

#include "sim/assets/vfs.hpp"
#include <fstream>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__) || defined(__linux__)
#include <fcntl.h>
#include <stdio.h>
#endif

namespace obskur::editor {
namespace {
namespace fs = std::filesystem;
using Path = fs::path;

struct Files {
    Path map, pending;
};

// Refuse symlinks below the chosen project, including recovery files.
std::optional<Files> files(const Path& project, const std::string& text) {
    if (project.empty() || assets::normalizePath(text) != text ||
        text.find('\0') != std::string::npos)
        return std::nullopt;
    std::error_code ec;
    auto path = project;
    const Path relative(std::u8string(text.begin(), text.end()));
    for (const auto& part : relative) {
        path /= part;
        if (fs::is_symlink(fs::symlink_status(path, ec))) return std::nullopt;
        if (ec && ec != std::errc::no_such_file_or_directory) return std::nullopt;
    }
    auto pending = path;
    pending += ".obskur-pending";
    if (fs::is_symlink(fs::symlink_status(pending, ec))) return std::nullopt;
    return Files{path, pending};
}

std::optional<std::string> readFile(const Path& path, std::size_t limit) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(path, ec))) return std::nullopt;
    std::ifstream input(path, std::ios::binary);
    if (!input) return std::nullopt;
    std::string bytes;
    char buffer[8192];
    while (input.read(buffer, sizeof buffer) || input.gcount() > 0) {
        const auto count = static_cast<std::size_t>(input.gcount());
        if (count > limit - bytes.size()) return std::nullopt;
        bytes.append(buffer, count);
    }
    if (!input.eof() || input.bad()) return std::nullopt;
    return bytes;
}

bool writeFile(const Path& path, const std::string& bytes) {
    std::ofstream out(path, std::ios::binary);
    out << bytes;
    out.close();
    return out.good();
}

// The source may change after the final byte check. Preserve the actual file
// displaced by the atomic operation, including in that narrow race.
std::optional<Path> exchangeFiles(const Path& map, const Path& candidate) {
#if defined(_WIN32)
    auto displaced = candidate;
    displaced += ".old";
    if (!ReplaceFileW(map.c_str(), candidate.c_str(), displaced.c_str(), 0, nullptr, nullptr))
        return std::nullopt;
    return displaced;
#elif defined(__APPLE__)
    if (renamex_np(map.c_str(), candidate.c_str(), RENAME_SWAP) != 0) return std::nullopt;
    return candidate;
#elif defined(__linux__)
    if (renameat2(AT_FDCWD, map.c_str(), AT_FDCWD, candidate.c_str(), RENAME_EXCHANGE) != 0)
        return std::nullopt;
    return candidate;
#else
    (void)map;
    (void)candidate;
    return std::nullopt;
#endif
}
} // namespace

MapSave DocumentStorage::stage(const std::string& edited) const {
    const auto f = files(project, path);
    if (!f) return MapSave::Invalid;
    std::error_code ec;
    if (!fs::create_directory(f->pending, ec))
        return ec ? MapSave::IoError : MapSave::RecoveryPending;
    if (!writeFile(f->pending / "original", std::string(original.value_or(""))) ||
        !writeFile(f->pending / "edited", edited) ||
        !writeFile(f->pending / "ready", original ? "1" : "new"))
        return MapSave::IoError;
    return MapSave::Staged;
}

std::optional<std::string> DocumentStorage::recover(std::size_t limit) const {
    const auto f = files(project, path);
    if (!f || readFile(f->pending / "ready", 3) != (original ? "1" : "new") ||
        readFile(f->pending / "original", original.value_or("").size()) != original.value_or(""))
        return {};
    return readFile(f->pending / "edited", limit);
}

MapSave DocumentStorage::publish(const std::string& edited) const {
    const auto f = files(project, path);
    if (!f || recover(edited.size()) != edited) return MapSave::Invalid;
    std::error_code ec;
    const auto matches = [&] {
        if (original) return readFile(f->map, original->size()) == *original;
        return fs::symlink_status(f->map, ec).type() == fs::file_type::not_found;
    };
    if (!matches()) return MapSave::Conflict;
    // Only one publisher can enter. Never truncate a prior recovery copy.
    const auto lock = f->pending / "publishing";
    if (!fs::create_directory(lock, ec)) return ec ? MapSave::IoError : MapSave::RecoveryPending;
    const auto candidate = lock / "map";
    if (!writeFile(candidate, edited)) return MapSave::IoError;
    if (!matches()) return MapSave::Conflict;
    Path displaced = candidate;
    if (original) {
        const auto old = exchangeFiles(f->map, candidate);
        if (!old) return MapSave::IoError;
        if (readFile(*old, original->size()) != *original) return MapSave::Conflict;
        displaced = *old;
    } else {
        // Link the complete candidate without replacing a concurrent creator.
        fs::create_hard_link(candidate, f->map, ec);
        if (ec) return ec == std::errc::file_exists ? MapSave::Conflict : MapSave::IoError;
    }
    if (readFile(f->map, edited.size()) != edited) return MapSave::Conflict;
    // Remove only this transaction's files. Other contents must survive.
    for (const auto& entry : {displaced, lock, f->pending / "ready", f->pending / "edited",
                              f->pending / "original", f->pending})
        fs::remove(entry, ec);
    return MapSave::Saved;
}

MapSave MapSession::stage(const Path& project) const {
    if (!document_.editable() || project.empty()) return MapSave::Invalid;
    if (!dirty()) return MapSave::Unchanged;
    return DocumentStorage{project, document_.path_, document_.source_}.stage(
        *document_.serialize());
}

bool MapSession::recover(const Path& project) {
    if (!document_.editable() || dirty()) return false;
    auto edited = DocumentStorage{project, document_.path_, document_.source_}.recover();
    if (!edited) return false;
    auto candidate = MapDocument::open(document_.path_, *edited);
    if (!candidate.editable() || candidate.serialize() != edited) return false;
    return commit(std::move(candidate.root_), {});
}

MapSave MapSession::publish(const Path& project) {
    if (!document_.editable() || !dirty()) return MapSave::Invalid;
    const auto edited = *document_.serialize();
    const auto result =
        DocumentStorage{project, document_.path_, document_.source_}.publish(edited);
    if (result == MapSave::Saved) {
        document_.source_ = edited;
        saved_ = edited;
        dirty_ = false;
    }
    return result;
}

MapSave MapSession::save(const Path& project) {
    auto result = stage(project);
    return result == MapSave::Staged ? publish(project) : result;
}
} // namespace obskur::editor
