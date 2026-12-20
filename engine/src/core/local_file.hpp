#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

namespace obskur {

namespace detail {
// Buffer is a byte vector or a string. Stream-buffer iterators can throw on a
// failed read even when exceptions on the input stream are disabled.
template <class Buffer>
std::optional<Buffer> readLocalFile(const std::filesystem::path& path, bool* missing) {
    std::error_code ec;
    const auto status = std::filesystem::status(path, ec);
    if (missing)
        *missing = status.type() == std::filesystem::file_type::not_found &&
                   (!ec || ec == std::errc::no_such_file_or_directory);
    if (ec || !std::filesystem::is_regular_file(status)) return std::nullopt;

    std::ifstream input(path, std::ios::binary);
    if (!input) return std::nullopt;
    std::array<typename Buffer::value_type, 8192> chunk;
    Buffer bytes;
    do {
        input.read(reinterpret_cast<char*>(chunk.data()),
                   static_cast<std::streamsize>(chunk.size()));
        bytes.insert(bytes.end(), chunk.data(), chunk.data() + input.gcount());
    } while (input);
    if (input.bad() || !input.eof()) return std::nullopt;
    return bytes;
}
} // namespace detail

// A missing first-run preference is distinct from a present file we could not read.
inline std::optional<std::string> readLocalText(const std::filesystem::path& path,
                                                bool* missing = nullptr) {
    return detail::readLocalFile<std::string>(path, missing);
}

inline std::optional<std::vector<std::uint8_t>> readLocalBytes(const std::filesystem::path& path) {
    return detail::readLocalFile<std::vector<std::uint8_t>>(path, nullptr);
}

} // namespace obskur
