#pragma once
#include "editor/timeline_session.hpp"
#include <memory>
namespace obskur::editor {
struct OverlayFrame;
struct TimelineEditor {
    TimelineSession session;
    std::string name = "welcome", message;
    int selected = -1, track = 0, tick = 0;
};
void drawTimelineEditor(const OverlayFrame&, std::shared_ptr<TimelineEditor>& state, bool& open);
} // namespace obskur::editor
