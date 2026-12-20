#include "editor/hud_session.hpp"

#include <fstream>
#include <utility>

namespace obskur::editor {
namespace fs = std::filesystem;

ui::HudLayout exampleHud() {
    using ui::Anchor;
    ui::HudLayout h;
    h.components = {
        {.name = "Portrait", .size = {32, 32}, .frame = "panel", .colour = "title"},
        {.name = "Journal", .size = {104, 32}, .flow = ui::HudFlow::Column, .padding = 4},
        {.name = "Belt", .size = {106, 28}, .flow = ui::HudFlow::Row, .frame = "none"},
        {.name = "Ability", .frame = "button", .colour = "accent"}};
    h.nodes = {{"portrait", 0, -1, Anchor::TopLeft, {4, 4}, "Hero"},
               {"quest", 1, -1, Anchor::TopRight, {-4, 4}, "The old bell"},
               {"abilities", 2, -1, Anchor::BottomRight, {-4, -4}, ""}};
    for (int i = 1; i <= 4; ++i)
        h.nodes.push_back(
            {"slot" + std::to_string(i), 3, 2, Anchor::Centre, {}, std::to_string(i)});
    h.components.push_back({.name = "Resource", .size = {68, 10}, .frame = "track"});
    h.components.push_back({.name = "Target", .size = {98, 14}, .frame = "panel"});
    h.nodes.push_back({"hp", 4, -1, Anchor::TopLeft, {40, 7}, ""});
    h.nodes.push_back({"mp", 4, -1, Anchor::TopLeft, {40, 19}, ""});
    h.nodes.push_back({"target", 5, -1, Anchor::Top, {0, 40}, "Warden"});
    return h;
}

HudSession::HudSession(fs::path project) : project_(std::move(project)) {
    if (project_.empty()) return;
    std::error_code ec;
    const auto path = project_ / "hud.json";
    const auto status = fs::symlink_status(path, ec);
    if (status.type() == fs::file_type::not_found) {
        editable_ = fs::is_directory(project_, ec);
        return;
    }
    if (!fs::is_regular_file(status)) return;
    const auto size = fs::file_size(path, ec);
    if (ec || size > 256 * 1024) return;
    std::ifstream in(path, std::ios::binary);
    std::string source(std::size_t(size), '\0');
    if (!in.read(source.data(), std::streamsize(size)) ||
        in.peek() != std::char_traits<char>::eof() || in.bad())
        return;
    auto parsed = ui::parseHud(source);
    if (!parsed) return;
    original_ = std::move(source);
    saved_ = current_ = std::move(*parsed);
    editable_ = true;
}

bool HudSession::replace(Layout next) {
    if (!editable_ || next == current_ || !ui::serializeHud(next)) return false;
    if (undo_.size() == 64) undo_.erase(undo_.begin());
    undo_.push_back(std::move(current_));
    current_ = std::move(next);
    redo_.clear();
    return true;
}

bool HudSession::removeNode(int index) {
    if (index < 0 || std::size_t(index) >= current_.nodes.size()) return false;
    auto next = current_;
    for (auto& n : next.nodes) {
        if (n.parent == index) return false; // explicitly reparent or remove children first
        if (n.parent > index) --n.parent;
    }
    next.nodes.erase(next.nodes.begin() + index);
    return replace(std::move(next));
}

bool HudSession::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(std::move(current_));
    current_ = std::move(undo_.back());
    undo_.pop_back();
    return true;
}

bool HudSession::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(std::move(current_));
    current_ = std::move(redo_.back());
    redo_.pop_back();
    return true;
}

DocumentStorage HudSession::storage() const {
    return {project_, "hud.json", original_};
}

MapSave HudSession::stage() const {
    if (!editable_) return MapSave::Invalid;
    if (!dirty()) return MapSave::Unchanged;
    return storage().stage(*ui::serializeHud(current_));
}

bool HudSession::recover() {
    if (!editable_ || dirty()) return false;
    const auto bytes = storage().recover(256 * 1024);
    if (!bytes) return false;
    auto parsed = ui::parseHud(*bytes);
    return parsed && ui::serializeHud(*parsed) == bytes && replace(std::move(*parsed));
}

MapSave HudSession::publish() {
    if (!editable_ || !dirty()) return MapSave::Invalid;
    const auto bytes = *ui::serializeHud(current_);
    auto result = storage().publish(bytes);
    if (result == MapSave::Saved) {
        original_ = bytes;
        saved_ = current_;
    }
    return result;
}

MapSave HudSession::save() {
    const auto result = stage();
    return result == MapSave::Staged ? publish() : result;
}
} // namespace obskur::editor
