#pragma once
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace obskur::editor {
enum class MapSave { Saved, Staged, Unchanged, Conflict, RecoveryPending, Invalid, IoError };

// M19 recovery and publication protocol for project documents. A missing
// original means creation. Publication must then fail if any file appears.
struct DocumentStorage {
    std::filesystem::path project;
    std::string path;
    const std::optional<std::string_view> original;
    MapSave stage(const std::string& edited) const;
    std::optional<std::string>
    recover(std::size_t limit = std::numeric_limits<std::size_t>::max()) const;
    MapSave publish(const std::string& edited) const;
};
} // namespace obskur::editor
