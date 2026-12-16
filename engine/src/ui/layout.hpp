#pragma once

// Layout helpers for the game UI (ARCHITECTURE.md §12, roadmap M9.3): rectangles in whole UI
// pixels, anchored inside a parent, inset by margins and stacked along an axis. Everything is
// integer, so a layout never lands between pixels.

#include <glm/vec2.hpp>

namespace obskur::ui {

// A rectangle in UI pixels: top-left corner, y down, and size.
struct Rect {
    glm::ivec2 pos{0, 0};
    glm::ivec2 size{0, 0};

    int right() const { return pos.x + size.x; }
    int bottom() const { return pos.y + size.y; }
    bool contains(glm::ivec2 p) const {
        return p.x >= pos.x && p.y >= pos.y && p.x < right() && p.y < bottom();
    }
    friend bool operator==(const Rect&, const Rect&) = default;
};

// Space kept free inside an edge, in pixels.
struct Margin {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    static constexpr Margin all(int m) { return {m, m, m, m}; }
    static constexpr Margin symmetric(int x, int y) { return {x, y, x, y}; }
};

enum class Anchor {
    TopLeft,
    Top,
    TopRight,
    Left,
    Centre,
    Right,
    BottomLeft,
    Bottom,
    BottomRight,
};

// The parent shrunk by the margin on each side (never below zero size).
Rect inset(const Rect& parent, const Margin& margin);

// A size × size rectangle placed at the anchor of the parent, moved inward by margin (on the
// anchored sides). Centred placements round toward the top-left.
Rect anchored(const Rect& parent, glm::ivec2 size, Anchor anchor, const Margin& margin = {});

enum class Axis { Horizontal, Vertical };
enum class Align { Start, Centre, End };

// Places rectangles one after another along an axis with a gap between them, aligned across it.
class Stack {
public:
    Stack(const Rect& area, Axis axis, int gap = 0, Align align = Align::Start);

    // The next item's rectangle. Items past the end of the area still get rectangles.
    Rect next(glm::ivec2 size);
    // Skips pixels along the axis.
    void skip(int pixels) { cursor_ += pixels; }
    // The pixels used so far along the axis (gaps included, none after the last item).
    int used() const { return used_; }

private:
    Rect area_;
    Axis axis_;
    int gap_;
    Align align_;
    int cursor_ = 0;
    int count_ = 0;
    int used_ = 0;
};

} // namespace obskur::ui
