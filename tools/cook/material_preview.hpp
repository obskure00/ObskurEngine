#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace obskur::cook {
// Writes an offline rotating light study for one zero-based Aseprite frame.
// Returns an empty string on success. Never reuses an existing directory.
std::string materialPreview(const std::filesystem::path& sheet, std::size_t frame,
                            const std::filesystem::path& destination);
} // namespace obskur::cook
