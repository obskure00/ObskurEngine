#pragma once

// The game UI's draw list (ARCHITECTURE.md §12, roadmap M9.3): rectangles, images, 9-slice
// panels, bars and text, all on whole UI pixels. It is headless: the game (and later the widget
// toolkit) fills it, and render::UiRenderer draws it into the UI target, which the upscale lays
// over the world at the same integer scale and without the smooth camera's offset.

#include "ui/font.hpp"
#include "ui/layout.hpp"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace obskur::ui {

// A texture the UI renderer knows (Engine::uiTexture). 0 is a 1×1 white texel, for flat fills.
using TextureId = std::uint32_t;
inline constexpr TextureId kWhiteTexture = 0;

using Colour = glm::u8vec4;
inline constexpr Colour kWhite{255, 255, 255, 255};

// One textured rectangle: src (x, y, w, h in texels) stretched over dst (x, y, w, h in pixels,
// nearest texel), multiplied by colour. Drawn in list order, alpha blended.
struct Quad {
    glm::ivec4 dst{0, 0, 0, 0};
    glm::ivec4 src{0, 0, 1, 1};
    Colour colour = kWhite;
    TextureId texture = kWhiteTexture;
};

// A 9-slice: the source rectangle and its border widths. Corners stay as drawn, edges stretch
// along their length and the centre in both directions (or is left out).
struct NineSlice {
    glm::ivec4 src{0, 0, 0, 0};
    Margin border{};
    bool centre = true;
};

// A loaded font and its page texture.
struct FontFace {
    std::shared_ptr<const Font> font;
    TextureId texture = kWhiteTexture;
    explicit operator bool() const { return font != nullptr; }
};

enum class BarFill { LeftToRight, RightToLeft, BottomToTop, TopToBottom };

class DrawList {
public:
    void clear() { quads_.clear(); }
    bool empty() const { return quads_.empty(); }
    std::span<const Quad> quads() const { return quads_; }

    void quad(const Quad& q);
    // A flat rectangle.
    void rect(const Rect& r, Colour colour);
    // A rectangle's outline, thickness pixels wide inside it.
    void frame(const Rect& r, Colour colour, int thickness = 1);
    // An image (or part of one) stretched over dst; an icon is an image at its own size.
    void image(TextureId texture, glm::ivec4 src, const Rect& dst, Colour colour = kWhite);
    void icon(TextureId texture, glm::ivec4 src, glm::ivec2 pos, Colour colour = kWhite) {
        image(texture, src, {.pos = pos, .size = {src.z, src.w}}, colour);
    }
    // A 9-slice panel over dst. A dst smaller than the borders squeezes them.
    void nineSlice(TextureId texture, const NineSlice& slice, const Rect& dst,
                   Colour colour = kWhite);
    // A bar: back over the whole rectangle, then fill over the filled part, in whole pixels
    // (fraction is clamped to [0, 1] and rounded to the nearest pixel).
    void bar(const Rect& r, float fraction, Colour fill, Colour back,
             BarFill direction = BarFill::LeftToRight);
    // The part of r a bar fills.
    static Rect barFill(const Rect& r, float fraction, BarFill direction);
    // Text with its first line's top-left at pos. Returns its size (ui::measureText).
    glm::ivec2 text(const FontFace& face, glm::ivec2 pos, std::string_view text,
                    Colour colour = kWhite);
    // Text placed in r by anchor.
    glm::ivec2 text(const FontFace& face, const Rect& r, Anchor anchor, std::string_view text,
                    Colour colour = kWhite);

private:
    std::vector<Quad> quads_;
    std::vector<GlyphQuad> glyphs_; // scratch for text
};

} // namespace obskur::ui
