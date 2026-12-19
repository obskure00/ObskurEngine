#pragma once

#include <array>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>

namespace obskur {

// Local project and preference files live outside the asset VFS. Distinguish a missing
// first-run preference from a present file we could not read. Stream-buffer iterators
// can throw on read errors even when the stream has exceptions disabled.
inline std::optional<std::string> readLocalText(const std::filesystem::path& path,
                                                bool* missing = nullptr) {
    std::error_code ec;
    const auto status = std::filesystem::status(path, ec);
    if (missing)
        *missing = status.type() == std::filesystem::file_type::not_found &&
                   (!ec || ec == std::errc::no_such_file_or_directory);
    if (ec || !std::filesystem::is_regular_file(status)) return std::nullopt;

    std::ifstream input(path, std::ios::binary);
    if (!input) return std::nullopt;
    std::array<char, 8192> buffer;
    std::string text;
    do {
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        text.append(buffer.data(), static_cast<std::size_t>(input.gcount()));
    } while (input);
    if (input.bad() || !input.eof()) return std::nullopt;
    return text;
}

} // namespace obskur
