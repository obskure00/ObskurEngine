#pragma once

#include "rpg/combat/effects.hpp"
#include "sim/anim/sprite_sheet.hpp"

#include <string_view>

namespace obskur::editor {

std::optional<glm::vec2> effectAnchor(const anim::Frame& frame, std::string_view attachment,
                                      bool mirrored, glm::ivec2 previewPivot);
struct EffectEditor {
    rpg::EffectSequence sequence;
    std::string name = "impact";
    std::string message;
    float elapsed = 0;
    bool visible = false;
    bool preview = false;
    unsigned owner = 0;
    void hide();
    void controls(const anim::Frame& source, std::string_view prefs);
    void paint(glm::vec2 anchor, float scale, bool ground) const;
};
} // namespace obskur::editor
