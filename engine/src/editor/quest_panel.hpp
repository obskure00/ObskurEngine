#pragma once
#include "editor/quest_flow.hpp"

namespace obskur::editor {
struct RecordPanel;
struct QuestPanel {
    std::string quest, message;
    QuestFlow flow;
    std::vector<FlowIssue> knots;
    StorySample sample;
    std::vector<std::string> locales;
    StoryPreview preview;
    bool openForm = false;
    void invalidate();
    void draw(data::RecordDb& db, RecordPanel& panel, const assets::Vfs& files);
};
} // namespace obskur::editor
