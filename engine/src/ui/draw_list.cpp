#include "ui/draw_list.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace obskur::ui {

void DrawList::quad(const Quad& q) {
    if (q.dst.z <= 0 || q.dst.w <= 0 || q.colour.a == 0) return;
    quads_.push_back(q);
}

void DrawList::rect(const Rect& r, Colour colour) {
    quad({.dst = {r.pos, r.size}, .colour = colour});
}

void DrawList::frame(const Rect& r, Colour colour, int t) {
    t = std::min({t, r.size.x / 2 + r.size.x % 2, r.size.y / 2 + r.size.y % 2});
    if (t <= 0) return;
    rect({.pos = r.pos, .size = {r.size.x, t}}, colour);
    rect({.pos = {r.pos.x, r.bottom() - t}, .size = {r.size.x, t}}, colour);
    const int inner = r.size.y - 2 * t;
    if (inner <= 0) return;
    rect({.pos = {r.pos.x, r.pos.y + t}, .size = {t, inner}}, colour);
    rect({.pos = {r.right() - t, r.pos.y + t}, .size = {t, inner}}, colour);
}

void DrawList::image(TextureId texture, glm::ivec4 src, const Rect& dst, Colour colour) {
    quad({.dst = {dst.pos, dst.size}, .src = src, .colour = colour, .texture = texture});
}

void DrawList::nineSlice(TextureId texture, const NineSlice& s, const Rect& dst, Colour colour) {
    // Column and row edges in the source and the destination. Borders are squeezed in
    // proportion when dst is too small for them.
    const auto split = [](int srcStart, int srcSize, int a, int b, int dstStart, int dstSize) {
        int da = a, db = b;
        if (a + b > dstSize) {
            da = a + b > 0 ? dstSize * a / (a + b) : 0;
            db = dstSize - da;
        }
        return std::array<std::array<int, 4>, 2>{
            {{srcStart, srcStart + a, srcStart + srcSize - b, srcStart + srcSize},
             {dstStart, dstStart + da, dstStart + dstSize - db, dstStart + dstSize}}};
    };
    const auto cols = split(s.src.x, s.src.z, s.border.left, s.border.right, dst.pos.x, dst.size.x);
    const auto rows = split(s.src.y, s.src.w, s.border.top, s.border.bottom, dst.pos.y, dst.size.y);
    for (std::size_t r = 0; r < 3; ++r) {
        for (std::size_t c = 0; c < 3; ++c) {
            if (r == 1 && c == 1 && !s.centre) continue;
            const glm::ivec4 src{cols[0][c], rows[0][r], cols[0][c + 1] - cols[0][c],
                                 rows[0][r + 1] - rows[0][r]};
            const glm::ivec4 d{cols[1][c], rows[1][r], cols[1][c + 1] - cols[1][c],
                               rows[1][r + 1] - rows[1][r]};
            if (src.z <= 0 || src.w <= 0) continue;
            quad({.dst = d, .src = src, .colour = colour, .texture = texture});
        }
    }
}

Rect DrawList::barFill(const Rect& r, float fraction, BarFill direction) {
    const float f = std::clamp(fraction, 0.0f, 1.0f);
    const bool horizontal = direction == BarFill::LeftToRight || direction == BarFill::RightToLeft;
    const int length = horizontal ? r.size.x : r.size.y;
    const int filled = static_cast<int>(std::lround(f * float(length)));
    switch (direction) {
    case BarFill::LeftToRight:
        return {.pos = r.pos, .size = {filled, r.size.y}};
    case BarFill::RightToLeft:
        return {.pos = {r.right() - filled, r.pos.y}, .size = {filled, r.size.y}};
    case BarFill::TopToBottom:
        return {.pos = r.pos, .size = {r.size.x, filled}};
    case BarFill::BottomToTop:
        return {.pos = {r.pos.x, r.bottom() - filled}, .size = {r.size.x, filled}};
    }
    return r;
}

void DrawList::bar(const Rect& r, float fraction, Colour fill, Colour back, BarFill direction) {
    rect(r, back);
    rect(barFill(r, fraction, direction), fill);
}

glm::ivec2 DrawList::text(const FontFace& face, glm::ivec2 pos, std::string_view str,
                          Colour colour) {
    if (!face) return {0, 0};
    glyphs_.clear();
    const glm::ivec2 size = layoutText(*face.font, pos, str, &glyphs_);
    for (const GlyphQuad& g : glyphs_) {
        quad({.dst = g.dst, .src = g.src, .colour = colour, .texture = face.texture});
    }
    return size;
}

glm::ivec2 DrawList::text(const FontFace& face, const Rect& r, Anchor anchor, std::string_view str,
                          Colour colour) {
    if (!face) return {0, 0};
    const glm::ivec2 size = measureText(*face.font, str);
    return text(face, anchored(r, size, anchor).pos, str, colour);
}

} // namespace obskur::ui
