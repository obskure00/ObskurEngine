#include "editor/timeline_session.hpp"
#include "core/local_file.hpp"

namespace obskur::editor {
namespace fs = std::filesystem;
bool TimelineSession::open(const fs::path& project, std::string id) {
    if (dirty() || !rpg::timelineId(id)) return false;
    const auto file = project / rpg::timelinePath(id);
    std::error_code ec;
    if (!fs::is_directory(project, ec)) return false;
    const auto status = fs::symlink_status(file, ec);
    std::optional<std::string> source;
    rpg::Timeline initial;
    if (status.type() != fs::file_type::not_found) {
        if (!fs::is_regular_file(status) || fs::file_size(file, ec) > 256 * 1024 || ec)
            return false;
        source = readLocalText(file);
        if (!source) return false;
        std::string why;
        auto parsed = rpg::parseTimeline(*source, why);
        if (!parsed) return false;
        initial = std::move(*parsed);
    } else if (ec && ec != std::errc::no_such_file_or_directory)
        return false;
    project_ = project;
    id_ = std::move(id);
    original_ = std::move(source);
    saved_ = cues_ = std::move(initial);
    undo_.clear();
    redo_.clear();
    return true;
}
bool TimelineSession::replace(rpg::Timeline next) {
    if (id_.empty() || next.size() > 128 || next == cues_) return false;
    if (undo_.size() >= 64) undo_.erase(undo_.begin());
    undo_.push_back(std::move(cues_));
    cues_ = std::move(next);
    redo_.clear();
    return true;
}
bool TimelineSession::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(std::move(cues_));
    cues_ = std::move(undo_.back());
    undo_.pop_back();
    return true;
}
bool TimelineSession::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(std::move(cues_));
    cues_ = std::move(redo_.back());
    redo_.pop_back();
    return true;
}
bool TimelineSession::recover() {
    if (id_.empty() || dirty()) return false;
    DocumentStorage store{project_, rpg::timelinePath(id_), original_};
    auto data = store.recover(256 * 1024);
    if (!data) return false;
    std::string why;
    auto parsed = rpg::parseTimeline(*data, why);
    return parsed && rpg::serializeTimeline(*parsed) == data && replace(std::move(*parsed));
}
MapSave TimelineSession::save() {
    if (!dirty()) return MapSave::Unchanged;
    auto data = rpg::serializeTimeline(cues_);
    if (!data) return MapSave::Invalid;
    DocumentStorage store{project_, rpg::timelinePath(id_), original_};
    if (store.recover(256 * 1024) != data) {
        auto staged = store.stage(*data);
        if (staged != MapSave::Staged) return staged;
    }
    auto result = store.publish(*data);
    if (result == MapSave::Saved) {
        original_ = std::move(data);
        saved_ = cues_;
    }
    return result;
}
} // namespace obskur::editor
