#pragma once

#include "ui/theme.hpp"

#include <optional>
#include <string>
#include <vector>

namespace obskur::ui {

// Components are shared definitions. Instances refer to a definition by index
// and to an earlier container by index (-1 means the safe area).
enum class HudFlow { Free, Row, Column };
enum class HudState { Normal, Focused, Disabled };

struct HudComponent {
    std::string name;
    glm::ivec2 size{24, 24}, minimum{8, 8}, maximum{512, 512};
    HudFlow flow = HudFlow::Free;
    int padding = 2, gap = 2;
    std::string frame = "panel";
    std::string colour = "text";
    bool operator==(const HudComponent&) const = default;
};

struct HudNode {
    std::string name;
    int component = 0;
    int parent = -1;
    Anchor anchor = Anchor::TopLeft;
    glm::ivec2 offset{};
    std::string label;
    // Empty infers a binding from a reserved instance ID, otherwise a caption.
    std::string binding{};
    bool operator==(const HudNode&) const = default;
};

struct HudLayout {
    enum class Palette { Project, Amber, Frost };
    Palette palette = Palette::Project;
    std::vector<HudComponent> components;
    std::vector<HudNode> nodes;
    bool operator==(const HudLayout&) const = default;
};

bool validHud(const HudLayout& hud);
std::optional<HudLayout> parseHud(std::string_view bytes);
std::optional<std::string> serializeHud(const HudLayout& hud);
// Empty on invalid input. Keep one box per instance in paint order.
std::vector<Rect> arrangeHud(const HudLayout& hud, Rect safe);
void drawHudFrame(DrawList& list, const Theme& theme, const HudComponent& style, Rect box,
                  HudLayout::Palette palette, HudState state, std::string_view label);

} // namespace obskur::ui
