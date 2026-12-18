#pragma once

#include <nlohmann/json.hpp>

#include <optional>
#include <string>
#include <string_view>

namespace obskur::editor {

// Preserve the authoring tree. Runtime TiledMap deliberately omits editor metadata.
class MapDocument {
public:
    using Json = nlohmann::ordered_json;
    static MapDocument open(std::string_view path, std::string_view bytes);
    const Json& root() const { return root_; }
    const std::string& path() const { return path_; }
    const std::string& problem() const { return problem_; }
    bool editable() const { return problem_.empty(); }
    const Json* layer(int id) const;
    const Json* object(int id) const;
    std::optional<std::string> resolve(std::string_view reference) const;

    // Compare fresh bytes with the original file, never with formatted JSON.
    bool externallyChanged(std::optional<std::string_view> current) const {
        return !current || *current != source_;
    }
    std::optional<std::string> serialize() const;

private:
    friend class MapSession;
    MapDocument() = default;
    std::string validate() const;
    std::string path_, source_, problem_;
    Json root_;
};

} // namespace obskur::editor
