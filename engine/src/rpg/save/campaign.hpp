#pragma once

#include <filesystem>
#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

namespace obskur::rpg {
inline constexpr int kBackupCount = 2;
bool validProfile(std::string_view id);
std::filesystem::path generationPath(std::filesystem::path file, int generation);
// Disk documents are checked before migration. Generation zero is the live slot.
std::optional<nlohmann::json> readGeneration(const std::filesystem::path& file,
                                             std::string_view profile, int generation);
bool writeCampaign(const std::filesystem::path& file, std::string_view profile,
                   nlohmann::json document);
} // namespace obskur::rpg
