#pragma once
#include "editor/hud_session.hpp"
#include <memory>

namespace obskur::editor {
struct OverlayFrame;
struct HudEditor {
    explicit HudEditor(const std::filesystem::path& project) : session(project) {}
    HudSession session;
    int selected = -1;
    int preview = 0;
    int data = 0;
    int viewport = 0;
    bool dragging = false;
    glm::ivec2 delta{};
    glm::vec2 origin{};
    float zoom = 1;
    std::string message;
    void change(ui::HudLayout next);
};
void drawHudEditor(const OverlayFrame& frame, std::shared_ptr<HudEditor>& state, bool& open);
} // namespace obskur::editor
