#pragma once

// Bitmap fonts for the game UI (ARCHITECTURE.md §12, roadmap M9.3). Two sources:
// - BMFont (AngelCode) text descriptions (.fnt): glyph rectangles, offsets, advances and
//   kerning pairs, made by BMFont, Hiero and most pixel-font tools;
// - grid fonts (.json): an image of equal cells in character order, with advances measured from
//   the art (the rightmost opaque column) and an optional kerning table.
// Text is UTF-8; layout places each glyph on whole pixels.

#include "sim/assets/image.hpp"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace obskur::ui {

struct Glyph {
    glm::ivec4 src{0, 0, 0, 0};   // x, y, width, height in the font image
    glm::ivec2 offset{0, 0};      // from the pen (x) and the line's top (y) to the glyph's corner
    int advance = 0;              // pen movement after the glyph
};

struct Font {
    int lineHeight = 0;
    int base = 0;          // from the line's top to the baseline
    std::string image;     // the page image, relative to the font file
    std::unordered_map<char32_t, Glyph> glyphs;
    std::unordered_map<std::uint64_t, int> kerning; // (first << 32 | second) → pixels

    const Glyph* glyph(char32_t c) const;
    int kern(char32_t first, char32_t second) const;
    void setKern(char32_t first, char32_t second, int amount);
};

// Parses a BMFont text description. Only page 0 is used.
std::optional<Font> parseBmFont(std::string_view text, std::string* error);

// Parses a grid font description (JSON): {"type": "grid", "image", "cell": [w, h], "first",
// "columns", "count", "base", "lineHeight", "spacing", "spaceAdvance", "kerning": [[a, b, n]]}.
// image is its page, used to measure the glyphs.
std::optional<Font> parseGridFont(std::string_view json, const assets::Image& image,
                                  std::string* error);
// The page path named by a grid font description, or empty.
std::string gridFontImage(std::string_view json);

// UTF-8 to code points; invalid bytes become U+FFFD.
std::u32string decodeUtf8(std::string_view text);
// The characters of text the font has no glyph for (each once, in order; line breaks are not
// characters): a font's glyphs are its coverage, checked against a locale's strings (M11.4).
std::u32string missingGlyphs(const Font& font, std::string_view text);

// One glyph placed by layoutText: where it goes (x, y, width, height) and where it comes from.
struct GlyphQuad {
    glm::ivec4 dst{0, 0, 0, 0};
    glm::ivec4 src{0, 0, 0, 0};
};

// Lays out text with its first line's top-left corner at pos. '\n' starts a new line;
// characters the font lacks are skipped. Returns the size of the text's box.
glm::ivec2 layoutText(const Font& font, glm::ivec2 pos, std::string_view text,
                      std::vector<GlyphQuad>* out);
inline glm::ivec2 measureText(const Font& font, std::string_view text) {
    return layoutText(font, {0, 0}, text, nullptr);
}

} // namespace obskur::ui
