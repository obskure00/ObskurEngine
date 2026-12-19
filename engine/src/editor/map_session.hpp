#pragma once
#include "editor/map_document.hpp"

#include <filesystem>
#include <vector>

namespace obskur::editor {

enum class MapSave { Saved, Staged, Unchanged, Conflict, RecoveryPending, Invalid, IoError };

// One working copy per open map. Each command commits all selected objects or none.
class MapSession {
public:
    using Json = MapDocument::Json;
    using Selection = std::vector<int>;
    explicit MapSession(MapDocument source);
    const MapDocument& document() const { return document_; }
    const Selection& selection() const { return selection_; }
    bool dirty() const { return dirty_; }
    std::string title() const {
        return document_.path() + (!document_.editable() ? " [read-only]" : dirty_ ? " *" : "");
    }
    bool select(Selection ids);
    bool selectGroup(int member);
    bool create(int layer, Json object);
    bool erase();
    bool transform(double dx, double dy, double degrees = 0);
    bool duplicate(double dx, double dy);
    bool group();
    bool ungroup();
    bool setProperty(Json property);
    bool removeProperty(std::string_view name);
    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    // The caller supplies the project root. A pending save survives process exit.
    MapSave stage(const std::filesystem::path& project) const;
    MapSave publish(const std::filesystem::path& project);
    MapSave save(const std::filesystem::path& project);
    bool recover(const std::filesystem::path& project);

private:
    friend struct Geometry;
    int nextGroup() const;
    struct State {
        Json root;
        Selection selection;
    };
    bool commit(Json tree, Selection ids);
    bool transfer(std::vector<State>& from, std::vector<State>& to);
    bool property(std::string_view name, const Json* value);
    MapDocument document_;
    Selection selection_;
    std::string saved_;
    bool dirty_ = false;
    std::vector<State> undo_, redo_;
};
} // namespace obskur::editor
