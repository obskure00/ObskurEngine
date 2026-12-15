// Palette files (roadmap M7.1): .hex and GIMP .gpl.

#include "sim/assets/palette.hpp"

#include <doctest/doctest.h>

#include <format>
#include <string>

using obskur::assets::parseGplPalette;
using obskur::assets::parseHexPalette;
using obskur::assets::parsePalette;

TEST_CASE(".hex palettes: one rrggbb per line, comments and blank lines skipped") {
    const auto p = parseHexPalette("1a1423\n#FFfF00\r\n\n; comment\n// another\n000000\n");
    REQUIRE(p.has_value());
    REQUIRE(p->colors.size() == 3);
    CHECK(p->colors[0] == glm::u8vec3(0x1a, 0x14, 0x23));
    CHECK(p->colors[1] == glm::u8vec3(255, 255, 0));
    CHECK(p->colors[2] == glm::u8vec3(0, 0, 0));
    CHECK(p->contains({255, 255, 0, 255}));
    CHECK(!p->contains({255, 255, 1, 255}));
}

TEST_CASE(".hex palettes reject bad lines, empty files and more than 256 colours") {
    std::string error;
    CHECK(!parseHexPalette("123456\n12345\n", &error));
    CHECK(error == "line 2: expected six hex digits (rrggbb)");
    CHECK(!parseHexPalette("12345g\n", &error));
    CHECK(!parseHexPalette("\n; nothing\n", &error));
    CHECK(error == "the palette has no colours");
    std::string many;
    for (int i = 0; i < 257; ++i) many += std::format("{:06x}\n", i);
    CHECK(!parseHexPalette(many, &error));
    CHECK(error == "the palette has 257 colours; at most 256 are supported");
    many.resize(many.size() - 7);
    CHECK(parseHexPalette(many, &error)->colors.size() == 256);
}

TEST_CASE("GIMP palettes: header, name, columns, comments and R G B lines") {
    const char* text = "GIMP Palette\nName: Dusk\nColumns: 4\n#\n# comment\n"
                       " 26  20  35\tink\n255 255 0 yellow\n0 0 0\n";
    const auto p = parseGplPalette(text);
    REQUIRE(p.has_value());
    CHECK(p->name == "Dusk");
    REQUIRE(p->colors.size() == 3);
    CHECK(p->colors[0] == glm::u8vec3(26, 20, 35));
    CHECK(p->colors[1] == glm::u8vec3(255, 255, 0));
    std::string error;
    CHECK(!parseGplPalette("Paint Palette\n1 2 3\n", &error));
    CHECK(error == "line 1: expected \"GIMP Palette\"");
    CHECK(!parseGplPalette("GIMP Palette\n1 2 300\n", &error));
    CHECK(error == "line 2: expected three values 0-255 (R G B)");
}

TEST_CASE("parsePalette picks the parser by extension") {
    CHECK(parsePalette("p/a.hex", "ff0000\n")->colors.size() == 1);
    CHECK(parsePalette("a.gpl", "GIMP Palette\n1 2 3\n")->colors.size() == 1);
    std::string error;
    CHECK(!parsePalette("a.pal", "ff0000\n", &error));
    CHECK(error == "a.pal: palettes are .hex or .gpl files");
}
