#pragma once

// `obskur_cook ink` (ARCHITECTURE.md §15.8, D18, roadmap M14.1): compiles .ink stories with
// inklecate (v1.2.1) into the .ink.json the engine loads. The JSON sits next to the source and
// is committed, so nobody else needs inklecate. Files that another story INCLUDEs are compiled
// as part of it, not on their own.

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::cook {

// story.ink → story.ink.json, next to it.
std::filesystem::path inkJsonPath(const std::filesystem::path& source);
// The INCLUDE lines of an .ink source: the files they name, as written.
std::vector<std::string> inkIncludes(std::string_view source);
// The stories to compile under a folder (recursively), sorted: every .ink file that no other
// .ink file there INCLUDEs. A file is returned as is.
std::vector<std::filesystem::path> findInkStories(const std::filesystem::path& path);
// The inklecate arguments that compile `source` into `output`.
std::vector<std::string> inklecateArgs(const std::filesystem::path& source,
                                       const std::filesystem::path& output);

struct InkCookOptions {
    std::string inklecate = "inklecate"; // the executable, found on PATH unless a path is given
    // Compile into a temporary file and compare with the committed JSON instead of writing.
    bool check = false;
};

// Compiles one story. False (and logs) when inklecate fails, or in check mode when the committed
// JSON is missing or differs.
bool cookInk(const std::filesystem::path& source, const InkCookOptions& options);

} // namespace obskur::cook
