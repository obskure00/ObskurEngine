#pragma once
// M14.6. Disk format and migrations live below the player and editor.
#include <filesystem>
#include <functional>
#include <glm/vec3.hpp>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
namespace obskur::rpg {
class SaveFormat {
public:
    using Migration = std::function<void(nlohmann::json&)>;
    explicit SaveFormat(int version = 2);
    void registerMigration(int from, Migration step) { steps_[from] = std::move(step); }
    bool migrate(nlohmann::json& document) const;

private:
    int version_;
    std::map<int, Migration> steps_;
};
// Party members and persistent spawns use the same three world coordinates.
std::optional<glm::vec3> savedPosition(const nlohmann::json& value);
bool writeAtomic(const std::filesystem::path& file, std::string_view bytes);
} // namespace obskur::rpg
