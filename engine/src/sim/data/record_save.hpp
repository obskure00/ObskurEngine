#pragma once

#include <filesystem>
#include <span>
#include <string>

namespace obskur::data::detail {

// Internal publication boundary. Each candidate is staged and verified, and
// each existing file has a hard link in the batch's recovery directory.
struct RecordEdit {
    std::string file, bytes;
    std::filesystem::path live, candidate, backup;
    const std::string* original;
    bool displaced = false, installed = false;

    bool matches() const;
};

enum class Publication { Complete, RolledBack, Recover };
Publication publishBatch(std::span<RecordEdit> batch, std::string& failedFile);

} // namespace obskur::data::detail
