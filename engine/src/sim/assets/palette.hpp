#pragma once

// Palettes for palette mode (ARCHITECTURE.md §9.11, roadmap M7.1): `.hex` (one rrggbb per line,
// as Lospec exports) and GIMP `.gpl` files, at most 256 colours.

#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::assets {

inline constexpr std::size_t kMaxPaletteColors = 256;

struct Palette {
    std::string name;
    std::vector<glm::u8vec3> colors; // sRGB, in file order (the first of two equal ones wins)

    bool contains(glm::u8vec4 c) const;
};

// Parses a `.hex` file: one colour per line as six hex digits, an optional leading '#'; blank
// lines and lines starting with ';' or "//" are skipped. On failure returns nullopt with the line
// and the reason in *error.
std::optional<Palette> parseHexPalette(std::string_view text, std::string* error = nullptr);
// Parses a GIMP palette: the "GIMP Palette" header, optional "Name:" and "Columns:" lines,
// '#' comments, then "R G B [name]" lines in decimal.
std::optional<Palette> parseGplPalette(std::string_view text, std::string* error = nullptr);
// Picks the parser by the path's extension (.hex or .gpl).
std::optional<Palette> parsePalette(std::string_view path, std::string_view text,
                                    std::string* error = nullptr);

} // namespace obskur::assets
