#pragma once
#include "editor/document_storage.hpp"
#include "ui/hud_layout.hpp"

namespace obskur::editor {
ui::HudLayout exampleHud();

class HudSession {
public:
    using Layout = ui::HudLayout;
    // The target stays tied to the original project for the life of this session.
    explicit HudSession(std::filesystem::path project);
    const auto& project() const { return project_; }
    const Layout& layout() const { return current_; }
    bool editable() const { return editable_; }
    bool dirty() const { return current_ != saved_; }
    bool replace(Layout next);
    bool removeNode(int index);
    bool undo();
    bool redo();
    MapSave stage() const;
    bool recover();
    MapSave publish();
    MapSave save();

private:
    DocumentStorage storage() const;
    std::filesystem::path project_;
    std::optional<std::string> original_;
    bool editable_ = false;
    Layout current_, saved_;
    std::vector<Layout> undo_, redo_;
};
} // namespace obskur::editor
