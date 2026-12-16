#pragma once

// The virtual file system (ARCHITECTURE.md §13.3, roadmap M4.1). Assets are named by virtual
// paths such as "sprites/hero.json": relative, '/'-separated, without "." or ".." segments, the
// same on every platform. In development the paths resolve against loose folders (mounts); a
// packed archive for shipping is a later milestone and will be one more kind of mount.
//
// Reads are thread-safe once the mounts are set up: asset workers read through the same Vfs.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::assets {

// Normalises a virtual path: backslashes become '/', repeated and trailing '/' and "." segments
// are dropped. nullopt for an empty path, an absolute path (leading '/' or a drive letter) or one
// with a ".." segment, which could leave the mount.
std::optional<std::string> normalizePath(std::string_view path);

// The directory part of a virtual path ("maps/a.tmj" → "maps", "a.tmj" → "").
std::string parentPath(std::string_view path);
// Resolves `relative` against the directory of the virtual path `base`, as JSON files reference
// their images ("sprites/hero.json" + "hero.png" → "sprites/hero.png"; ".." segments step up).
// nullopt when the result would leave the root.
std::optional<std::string> resolveRelative(std::string_view base, std::string_view relative);

class Vfs {
public:
    // Adds a loose folder. Later mounts are searched first, so a game's folder can override
    // engine built-ins file by file. Returns false (and logs) when the folder does not exist.
    bool mount(const std::filesystem::path& folder);
    void clearMounts() { mounts_.clear(); }
    const std::vector<std::filesystem::path>& mounts() const { return mounts_; }

    // The real file a virtual path resolves to, or nullopt when no mount has it.
    std::optional<std::filesystem::path> resolve(std::string_view path) const;
    bool exists(std::string_view path) const { return resolve(path).has_value(); }

    // The files directly in a virtual folder whose names end in `extension` (".json"; empty for
    // all), from every mount, as sorted virtual paths without duplicates (M11.2).
    std::vector<std::string> list(std::string_view folder, std::string_view extension = {}) const;

    // The whole file. nullopt (with a logged reason) when it is missing or unreadable.
    std::optional<std::vector<std::uint8_t>> read(std::string_view path) const;
    std::optional<std::string> readText(std::string_view path) const;

    // The file's modification time as an opaque tick count, for hot reload (§13.3); nullopt when
    // it is missing. Only equality between two calls is meaningful.
    std::optional<std::int64_t> modifiedTime(std::string_view path) const;

private:
    std::vector<std::filesystem::path> mounts_; // searched back to front
};

} // namespace obskur::assets
