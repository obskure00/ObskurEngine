#pragma once
#include "ui/hud_layout.hpp"
#include "ui/rich_text.hpp"
#include <array>

namespace obskur::ui {

inline constexpr std::array<std::string_view, 14> kHudBindings{
    "caption", "portrait", "hp",    "mp",    "target", "quest", "slot1",
    "slot2",   "slot3",    "slot4", "slot5", "slot6",  "slot7", "slot8"};
std::string_view hudBinding(const HudNode& node);

struct HudContent {
    std::string label{};
    std::optional<Icon> icon{};
    std::optional<float> fraction{};
    Colour fill{214, 64, 72, 255};
    float cooldown = 0;
    std::optional<int> charges{};
    bool visible = true;
    bool active = false;
};

enum class HudPreview { Captions, Empty, Full, LongText, MissingIcon };
HudContent previewHud(const HudNode& node, const Theme& theme, HudPreview preview);
// Single-line labels elide at UTF-8 boundaries and hide below one line.
std::string fitHudText(const Font& font, Rect r, std::string_view text);
void drawCooldown(DrawList& list, Rect box, float remaining);
void drawHudContent(DrawList& list, const Theme& theme, const HudComponent& style, Rect box,
                    HudLayout::Palette palette, HudState state, const HudContent& content);

} // namespace obskur::ui
