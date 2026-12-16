#include "ui/layout.hpp"

#include <glm/common.hpp>

#include <algorithm>

namespace obskur::ui {
namespace {

// floor(a / 2) for any sign, so centred placements round the same way on both sides of zero.
int half(int a) {
    return a >= 0 ? a / 2 : -((-a + 1) / 2);
}

int place(int start, int extent, int size, int before, int after, int where) {
    if (where < 0) return start + before;
    if (where > 0) return start + extent - size - after;
    return start + before + half(extent - before - after - size);
}

} // namespace

Rect inset(const Rect& parent, const Margin& m) {
    return {.pos = parent.pos + glm::ivec2{m.left, m.top},
            .size = glm::max(parent.size - glm::ivec2{m.left + m.right, m.top + m.bottom},
                             glm::ivec2{0, 0})};
}

Rect anchored(const Rect& parent, glm::ivec2 size, Anchor anchor, const Margin& m) {
    const int a = static_cast<int>(anchor);
    const int col = a % 3 - 1; // −1 left, 0 centre, 1 right
    const int row = a / 3 - 1; // −1 top, 0 middle, 1 bottom
    return {.pos = {place(parent.pos.x, parent.size.x, size.x, m.left, m.right, col),
                    place(parent.pos.y, parent.size.y, size.y, m.top, m.bottom, row)},
            .size = size};
}

Stack::Stack(const Rect& area, Axis axis, int gap, Align align)
    : area_(area), axis_(axis), gap_(gap), align_(align) {}

Rect Stack::next(glm::ivec2 size) {
    const int along = axis_ == Axis::Horizontal ? 0 : 1;
    const int across = 1 - along;
    const int where = align_ == Align::Start ? -1 : align_ == Align::End ? 1 : 0;
    Rect r{.size = size};
    if (count_++ > 0) cursor_ += gap_;
    r.pos[along] = area_.pos[along] + cursor_;
    r.pos[across] = place(area_.pos[across], area_.size[across], size[across], 0, 0, where);
    cursor_ += size[along];
    used_ = cursor_;
    return r;
}

} // namespace obskur::ui
