#include "ui/hud_content.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace obskur::ui {
// Cap long localized labels before measuring, then elide at UTF-8 boundaries.
std::string fitHudText(const Font& font, Rect r, std::string_view text) {
    if (r.size.x <= 0 || r.size.y < font.lineHeight) return {};
    const auto line = text.substr(0, text.find_first_of("\r\n"));
    if (line.size() <= 512 && line.size() == text.size() && measureText(font, line).x <= r.size.x)
        return std::string(line);
    if (measureText(font, "...").x > r.size.x) return {};
    auto prefix = [&](std::size_t end) {
        while (end && end < line.size() && (static_cast<unsigned char>(line[end]) & 0xc0) == 0x80)
            --end;
        return std::string(line.substr(0, end)) + "...";
    };
    std::size_t lo = 0, hi = std::min<std::size_t>(line.size(), 512);
    while (lo < hi) {
        const auto mid = (lo + hi + 1) / 2;
        if (measureText(font, prefix(mid)).x <= r.size.x)
            lo = mid;
        else
            hi = mid - 1;
    }
    return prefix(lo);
}

std::string_view hudBinding(const HudNode& node) {
    if (!node.binding.empty()) return node.binding;
    if (std::ranges::find(kHudBindings, node.name) != kHudBindings.end()) return node.name;
    return "caption";
}

HudContent previewHud(const HudNode& node, const Theme& theme, HudPreview preview) {
    const auto binding = hudBinding(node);
    HudContent out;
    out.label = node.label;
    if (preview == HudPreview::Captions || binding == "caption") return out;
    out.label.clear();
    const bool empty = preview == HudPreview::Empty;
    if (binding == "hp" || binding == "mp" || binding == "target") {
        out.fraction = empty ? 0.f : 1.f;
        if (binding == "mp") out.fill = {72, 120, 220, 255};
        if (binding == "target") out.label = empty ? "" : "Warden";
    } else if (binding == "quest") {
        if (!empty)
            out.label = preview == HudPreview::LongText
                            ? "Find the missing bell before the last light fades from the orchard"
                            : "Ring the bell";
    } else if (!empty) {
        if (preview != HudPreview::MissingIcon) {
            if (const auto* icon = theme.icon("check.on"))
                out.icon = Icon{icon->texture, icon->src};
        }
        if (!out.icon) out.label = "?";
        if (binding.starts_with("slot")) {
            out.charges = 3;
            out.cooldown = float(binding.back() - '0') / 8.f;
        }
    }
    return out;
}

void drawCooldown(DrawList& list, Rect box, float remaining) {
    if (!std::isfinite(remaining) || remaining <= 0 || box.size.x <= 0 || box.size.y <= 0) return;
    constexpr Colour shade{6, 5, 14, 174};
    if (remaining >= 1) {
        list.rect(box, shade);
        return;
    }
    // Sweep clockwise from noon. Test the side of the moving ray at cell
    // centres and emit horizontal runs. The grid bounds work even for large art.
    const double angle = double(remaining) * 2 * std::numbers::pi;
    const auto dx = std::sin(angle), dy = -std::cos(angle);
    const int w = std::min(96, box.size.x), h = std::min(96, box.size.y);
    for (int y = 0; y < h; ++y) {
        const int py = y * box.size.y / h;
        int start = -1;
        for (int x = 0; x <= w; ++x) {
            const int u = 2 * x + 1 - w, v = 2 * y + 1 - h;
            const bool before = u * dy - v * dx >= -1e-8;
            const bool covered = x < w && (remaining <= .5f ? u >= 0 && before : u >= 0 || before);
            if (covered && start < 0) start = x;
            if (!covered && start >= 0) {
                const int px = start * box.size.x / w;
                list.rect({box.pos + glm::ivec2{px, py},
                           {x * box.size.x / w - px, (y + 1) * box.size.y / h - py}},
                          shade);
                start = -1;
            }
        }
    }
}

void drawHudContent(DrawList& list, const Theme& theme, const HudComponent& style, Rect box,
                    HudLayout::Palette palette, HudState state, const HudContent& content) {
    if (!content.visible || box.size.x <= 0 || box.size.y <= 0) return;
    drawHudFrame(list, theme, style, box, palette, content.active ? HudState::Focused : state, {});
    const auto inner = inset(box, Margin::all(style.padding));
    if (inner.size.x <= 0 || inner.size.y <= 0) return;
    if (content.fraction) {
        const auto value =
            std::isfinite(*content.fraction) ? std::clamp(*content.fraction, 0.f, 1.f) : 0.f;
        list.bar(inner, value, content.fill, {32, 26, 40, 255});
    }
    if (content.icon) list.image(content.icon->texture, content.icon->src, inner);
    if (theme.font && !content.label.empty()) {
        auto label = fitHudText(*theme.font.font, inner, content.label);
        if (theme.highContrast && !label.empty()) {
            auto backing = anchored(inner, measureText(*theme.font.font, label), Anchor::Centre);
            list.rect(backing, {0, 0, 0, 255});
        }
        list.text(theme.font, inner, Anchor::Centre, label,
                  theme.highContrast
                      ? kWhite
                      : theme.colour(state == HudState::Disabled ? "textDisabled" : style.colour));
    }
    drawCooldown(list, inner, content.cooldown);
    if (theme.font && content.charges) {
        const auto count =
            fitHudText(*theme.font.font, inner, std::to_string(std::max(0, *content.charges)));
        const auto size = measureText(*theme.font.font, count);
        list.rect(anchored(inner, size, Anchor::BottomRight), {10, 8, 16, 215});
        list.text(theme.font, inner, Anchor::BottomRight, count);
    }
}
} // namespace obskur::ui
