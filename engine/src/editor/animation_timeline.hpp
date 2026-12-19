#pragma once

namespace obskur::editor {
struct InspectorOverlayInfo;
// Inside an ImGui window. Stores the tag and cursor in that window's state.
void drawTimeline(const InspectorOverlayInfo& info);
} // namespace obskur::editor
