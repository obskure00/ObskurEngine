// The headless game UI (roadmap M9.3, ARCHITECTURE.md §12): layout helpers in whole pixels,
// BMFont and grid fonts with kerning, text layout, and the draw list's 9-slices and bars.

#include "sim/assets/image.hpp"
#include "sim/assets/vfs.hpp"
#include "ui/draw_list.hpp"
#include "ui/font.hpp"
#include "ui/layout.hpp"

#include <doctest/doctest.h>

#include <string>

namespace {

using obskur::assets::Image;
using namespace obskur::ui;

constexpr const char* kBmFont = R"(info face="Tiny" size=8 bold=0 italic=0
common lineHeight=9 base=7 scaleW=64 scaleH=64 pages=1 packed=0
page id=0 file="tiny.png"
chars count=3
char id=65 x=0 y=0 width=5 height=7 xoffset=0 yoffset=1 xadvance=6 page=0 chnl=15
char id=86 x=6 y=0 width=5 height=7 xoffset=0 yoffset=1 xadvance=6 page=0 chnl=15
char id=32 x=0 y=0 width=0 height=0 xoffset=0 yoffset=0 xadvance=3 page=0 chnl=15
kernings count=1
kerning first=65 second=86 amount=-1
)";

} // namespace

TEST_CASE("ui layout: anchors, margins and stacks land on whole pixels") {
    const Rect screen{.pos = {0, 0}, .size = {240, 135}};
    CHECK(anchored(screen, {20, 10}, Anchor::TopLeft, Margin::all(4)) ==
          Rect{.pos = {4, 4}, .size = {20, 10}});
    CHECK(anchored(screen, {20, 10}, Anchor::BottomRight, Margin::all(4)) ==
          Rect{.pos = {216, 121}, .size = {20, 10}});
    // Odd space rounds toward the top-left.
    CHECK(anchored(screen, {21, 10}, Anchor::Centre) == Rect{.pos = {109, 62}, .size = {21, 10}});
    CHECK(anchored(screen, {20, 10}, Anchor::Top, {.top = 3}) ==
          Rect{.pos = {110, 3}, .size = {20, 10}});
    CHECK(inset(screen, {.left = 2, .top = 3, .right = 4, .bottom = 5}) ==
          Rect{.pos = {2, 3}, .size = {234, 127}});
    CHECK(inset({.size = {4, 4}}, Margin::all(3)).size == glm::ivec2{0, 0});

    Stack column({.pos = {10, 20}, .size = {50, 100}}, Axis::Vertical, 2, Align::Centre);
    CHECK(column.next({30, 8}) == Rect{.pos = {20, 20}, .size = {30, 8}});
    CHECK(column.next({50, 8}) == Rect{.pos = {10, 30}, .size = {50, 8}});
    CHECK(column.used() == 18);
    Stack row({.pos = {0, 0}, .size = {100, 10}}, Axis::Horizontal, 1, Align::End);
    CHECK(row.next({5, 4}) == Rect{.pos = {0, 6}, .size = {5, 4}});
    CHECK(row.next({5, 10}) == Rect{.pos = {6, 0}, .size = {5, 10}});
}

TEST_CASE("ui fonts: BMFont text with kerning") {
    std::string error;
    const auto font = parseBmFont(kBmFont, &error);
    REQUIRE_MESSAGE(font.has_value(), error);
    CHECK(font->lineHeight == 9);
    CHECK(font->base == 7);
    CHECK(font->image == "tiny.png");
    REQUIRE(font->glyph(U'V') != nullptr);
    CHECK(font->glyph(U'V')->src == glm::ivec4{6, 0, 5, 7});
    CHECK(font->kern(U'A', U'V') == -1);
    CHECK(font->kern(U'V', U'A') == 0);

    std::vector<GlyphQuad> quads;
    const glm::ivec2 size = layoutText(*font, {10, 20}, "AV A\nV", &quads);
    REQUIRE(quads.size() == 4);
    CHECK(quads[0].dst == glm::ivec4{10, 21, 5, 7});
    CHECK(quads[1].dst == glm::ivec4{15, 21, 5, 7}); // 6 advance, −1 kerning
    CHECK(quads[2].dst == glm::ivec4{24, 21, 5, 7}); // a 3-pixel space
    CHECK(quads[3].dst == glm::ivec4{10, 30, 5, 7}); // the next line
    CHECK(size == glm::ivec2{19, 18});
    // Unknown characters are skipped.
    CHECK(measureText(*font, "A?A") == measureText(*font, "AA"));

    CHECK_FALSE(parseBmFont("char id=65 x=0", &error).has_value());
}

TEST_CASE("ui fonts: grid fonts measure their glyphs from the art") {
    // Two 4×5 cells: 'I' two columns wide, 'J' three.
    Image page(8, 5);
    for (int y = 0; y < 5; ++y) page.set(1, y, {255, 255, 255, 255});
    for (int x = 4; x < 7; ++x) page.set(x, 2, {255, 255, 255, 255});
    const std::string json = R"({"type": "grid", "image": "g.png", "cell": [4, 5],
        "first": 73, "columns": 2, "count": 2, "base": 4, "lineHeight": 6, "spacing": 1,
        "kerning": [["I", "J", -2]]})";
    std::string error;
    const auto font = parseGridFont(json, page, &error);
    REQUIRE_MESSAGE(font.has_value(), error);
    CHECK(gridFontImage(json) == "g.png");
    REQUIRE(font->glyph(U'I') != nullptr);
    CHECK(font->glyph(U'I')->src == glm::ivec4{0, 0, 2, 5});
    CHECK(font->glyph(U'I')->advance == 3);
    CHECK(font->glyph(U'J')->src == glm::ivec4{4, 0, 3, 5});
    CHECK(font->kern(U'I', U'J') == -2);
    CHECK(measureText(*font, "IJ") == glm::ivec2{4, 6});
    CHECK(font->lineHeight == 6);
}

TEST_CASE("ui fonts: the stock pixel font covers printable ASCII") {
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));
    const auto json = vfs.readText("ui/pixel5x7.json");
    REQUIRE(json.has_value());
    const auto bytes = vfs.read("ui/" + gridFontImage(*json));
    REQUIRE(bytes.has_value());
    const auto page = obskur::assets::decodePng(*bytes, "pixel5x7.png");
    REQUIRE(page.has_value());
    std::string error;
    const auto font = parseGridFont(*json, *page, &error);
    REQUIRE_MESSAGE(font.has_value(), error);
    for (char32_t c = 32; c <= 126; ++c) CHECK_MESSAGE(font->glyph(c) != nullptr, int(c));
    CHECK(font->glyph(U'A')->advance == 6);
    CHECK(font->glyph(U'i')->advance == 2);
    CHECK(font->glyph(U' ')->advance == 3);
    CHECK(font->kern(U'T', U'o') == -1);
    CHECK(measureText(*font, "Hello") == glm::ivec2{23, 10});
}

TEST_CASE("ui text: UTF-8 decoding") {
    CHECK(decodeUtf8("A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x99\x82") == U"Aé€\U0001F642");
    CHECK(decodeUtf8("\xFF"
                     "A") == U"�A");
    CHECK(decodeUtf8("\xC3") == U"�");
}

TEST_CASE("ui draw list: 9-slices keep their corners, bars fill whole pixels") {
    DrawList list;
    const NineSlice slice{.src = {0, 0, 9, 9}, .border = Margin::all(3)};
    list.nineSlice(5, slice, {.pos = {10, 10}, .size = {30, 20}});
    REQUIRE(list.quads().size() == 9);
    // Corners at their own size, edges and the centre stretched.
    CHECK(list.quads()[0].dst == glm::ivec4{10, 10, 3, 3});
    CHECK(list.quads()[0].src == glm::ivec4{0, 0, 3, 3});
    CHECK(list.quads()[1].dst == glm::ivec4{13, 10, 24, 3});
    CHECK(list.quads()[1].src == glm::ivec4{3, 0, 3, 3});
    CHECK(list.quads()[4].dst == glm::ivec4{13, 13, 24, 14});
    CHECK(list.quads()[8].dst == glm::ivec4{37, 27, 3, 3});
    for (const Quad& q : list.quads()) CHECK(q.texture == 5);

    list.clear();
    list.nineSlice(5, {.src = {0, 0, 9, 9}, .border = Margin::all(3), .centre = false},
                   {.pos = {0, 0}, .size = {4, 4}});
    // Squeezed borders: 2 + 2 pixels, no edges or centre left.
    REQUIRE(list.quads().size() == 4);
    CHECK(list.quads()[0].dst == glm::ivec4{0, 0, 2, 2});
    CHECK(list.quads()[3].dst == glm::ivec4{2, 2, 2, 2});

    const Rect bar{.pos = {0, 0}, .size = {10, 4}};
    CHECK(DrawList::barFill(bar, 0.34f, BarFill::LeftToRight) ==
          Rect{.pos = {0, 0}, .size = {3, 4}});
    CHECK(DrawList::barFill(bar, 0.36f, BarFill::RightToLeft) ==
          Rect{.pos = {6, 0}, .size = {4, 4}});
    CHECK(DrawList::barFill(bar, 2.0f, BarFill::BottomToTop) == bar);
    CHECK(DrawList::barFill(bar, 0.5f, BarFill::BottomToTop) ==
          Rect{.pos = {0, 2}, .size = {10, 2}});

    list.clear();
    list.bar(bar, 0.0f, kWhite, {0, 0, 0, 255});
    CHECK(list.quads().size() == 1); // an empty fill draws nothing
    list.clear();
    list.frame({.pos = {0, 0}, .size = {6, 5}}, kWhite);
    CHECK(list.quads().size() == 4);
    list.clear();
    list.rect({.pos = {0, 0}, .size = {6, 5}}, {255, 255, 255, 0});
    CHECK(list.empty()); // fully transparent
}
