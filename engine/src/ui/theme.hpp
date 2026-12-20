#pragma once

// UI themes (ARCHITECTURE.md §12, D20, roadmap M9.5): one JSON file names the font, the
// colours, the 9-slices and the sounds of every widget, so a game restyles all its menus at once.
//
//   {
//     "font": "ui/pixel5x7.json",
//     "image": "ui/theme.png",                      // the default image of the slices
//     "colours": {"text": "#ece4ce", "textFocused": "#ffffff", ...},
//     "slices": {"panel": {"src": [0, 0, 9, 9], "border": [3, 3, 3, 3]},
//                "button.focused": {"src": [...], "border": [...], "image": "other.png"}, ...},
//     "icons": {"check.on": [x, y, w, h], ...},
//     "sounds": {"move": "ui/move.wav", "confirm": "...", "cancel": "..."},
//     "padding": 4, "gap": 2
//   }
//
// Slice names the toolkit draws: panel, modal, button, button.focused, button.disabled, tab,
// tab.active, tab.focused, track, fill, knob, knob.focused, item.focused. A missing slice falls
// back to flat colours, so a theme can start small.

#include "ui/draw_list.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace obskur::ui {

struct ThemeSlice {
    std::string image; // empty: the theme's image
    NineSlice slice{};
    TextureId texture = kWhiteTexture;
};

struct ThemeIcon {
    std::string image;
    glm::ivec4 src{0, 0, 0, 0};
    TextureId texture = kWhiteTexture;
};

struct Theme {
    std::string fontPath;
    FontFace font;
    std::string image;
    std::map<std::string, Colour, std::less<>> colours;
    std::map<std::string, ThemeSlice, std::less<>> slices;
    std::map<std::string, ThemeIcon, std::less<>> icons;
    std::map<std::string, std::string, std::less<>> sounds;
    int padding = 4;
    int gap = 2;
    bool highContrast = false; // runtime preference, independent of asset colours

    // A named colour, or fallback.
    Colour colour(std::string_view name, Colour fallback = kWhite) const;
    const ThemeSlice* slice(std::string_view name) const;
    const ThemeIcon* icon(std::string_view name) const;
    // Draws the named slice over r; without one, a flat rectangle of fallback (none if its
    // alpha is 0) with a 1-pixel frame of the "frame" colour when that is set.
    void drawSlice(DrawList& list, std::string_view name, const Rect& r, Colour fallback) const;
};

// Parses a theme. Paths stay unresolved until resolveTheme.
std::optional<Theme> parseTheme(std::string_view json, std::string* error);
// Parses "#rrggbb" or "#rrggbbaa".
std::optional<Colour> parseColour(std::string_view text);

// Loads the textures of the slices and icons (texture(path) gives a texture for an image path)
// and sets the font.
void resolveTheme(Theme& theme, const std::function<TextureId(const std::string&)>& texture,
                  FontFace font);

} // namespace obskur::ui
