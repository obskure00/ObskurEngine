#pragma once
#include "editor/document_storage.hpp"
#include "rpg/dialogue/timeline.hpp"

namespace obskur::editor {
class TimelineSession {
public:
    bool open(const std::filesystem::path& project, std::string id);
    const auto& id() const { return id_; }
    const auto& project() const { return project_; }
    const auto& cues() const { return cues_; }
    bool dirty() const { return cues_ != saved_; }
    bool replace(rpg::Timeline next);
    bool undo();
    bool redo();
    bool recover();
    MapSave save();

private:
    std::filesystem::path project_;
    std::string id_;
    std::optional<std::string> original_;
    rpg::Timeline cues_, saved_;
    std::vector<rpg::Timeline> undo_, redo_;
};
} // namespace obskur::editor
