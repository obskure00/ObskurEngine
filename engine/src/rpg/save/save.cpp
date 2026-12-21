#include "rpg/save/save.hpp"
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
namespace obskur::rpg {
SaveFormat::SaveFormat(int version) : version_(version) {
    registerMigration(1, [](auto& j) {
        if (j.contains("actors")) {
            j["party"] = j.at("actors");
            j.erase("actors");
        }
        if (!j.contains("party")) j["party"] = nlohmann::json::array();
    });
    registerMigration(2, [](auto& j) { j["encounters"] = nlohmann::json::array(); });
}
bool SaveFormat::migrate(nlohmann::json& document) const {
    const auto raw = document.find("version");
    if (version_ < 1 || raw == document.end() || !raw->is_number_integer()) return false;
    // Check the full JSON integer before narrowing it to a migration key.
    if (raw->is_number_unsigned() &&
        raw->get<std::uint64_t>() > static_cast<std::uint64_t>(version_))
        return false;
    const auto value = raw->get<std::int64_t>();
    if (value < 1 || value > version_) return false;
    int version = static_cast<int>(value);
    auto copy = document;
    while (version < version_) {
        auto step = steps_.find(version);
        if (step == steps_.end()) return false;
        step->second(copy);
        copy["version"] = ++version;
    }
    document = std::move(copy);
    return true;
}
std::optional<glm::vec3> savedPosition(const nlohmann::json& value) {
    if (!value.is_array() || value.size() != 3) return std::nullopt;
    glm::vec3 position{};
    for (int i = 0; i < 3; ++i) {
        const auto& coordinate = value[static_cast<std::size_t>(i)];
        if (!coordinate.is_number()) return std::nullopt;
        const double number = coordinate.get<double>();
        if (!std::isfinite(number) || std::abs(number) > std::numeric_limits<float>::max())
            return std::nullopt;
        position[i] = static_cast<float>(number);
    }
    return position;
}
bool writeAtomic(const std::filesystem::path& file, std::string_view bytes) {
    auto tmp = file;
    tmp += ".tmp";
    std::error_code ec;
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
    if (ec) return false;
    // Only regular files and missing paths are valid destinations. In particular, do
    // not open a redirected staging file or stage a write over a directory.
    const auto writablePath = [](const std::filesystem::path& path) {
        std::error_code error;
        const auto status = std::filesystem::symlink_status(path, error);
        return std::filesystem::is_regular_file(status) ||
               status.type() == std::filesystem::file_type::not_found;
    };
    if (!writablePath(file) || !writablePath(tmp)) return false;
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out << bytes;
    out.close();
    if (!out) return false;
    std::filesystem::rename(tmp, file, ec);
    return !ec;
}
} // namespace obskur::rpg
