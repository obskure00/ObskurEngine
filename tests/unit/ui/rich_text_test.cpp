// Rich text markup and the typewriter (roadmap M9.4, ARCHITECTURE.md §12).

#include "ui/rich_text.hpp"

#include <doctest/doctest.h>

#include <cstdlib>
#include <memory>
#include <string>

namespace {

using namespace obskur::ui;

// A monospace test font: every printable ASCII glyph 3×5 at advance 4, line height 7, base 5.
FontFace testFont() {
    auto font = std::make_shared<Font>();
    font->lineHeight = 7;
    font->base = 5;
    for (char32_t c = 33; c < 127; ++c) {
        font->glyphs[c] = {.src = {int(c) * 4, 0, 3, 5}, .advance = 4};
    }
    font->glyphs[U' '] = {.src = {0, 0, 0, 0}, .advance = 4};
    return {.font = font, .texture = 3};
}

} // namespace

TEST_CASE("rich text: colour, wave, icon and pause markup") {
    const RichText t =
        parseRichText("a[c=#ff0000]b[c=#00ff0080]c[/c]d[/c]e[wave]f[wave=3]g[/wave]h[/wave]i"
                      "[icon=key][pause=200]j[[k[bogus]",
                      {1, 2, 3, 255});
    CHECK(plainText(t) == U"abcdefghij[k[bogus]");
    REQUIRE(t.chars.size() == 20);
    CHECK(t.chars[0].colour == Colour{1, 2, 3, 255});
    CHECK(t.chars[1].colour == Colour{255, 0, 0, 255});
    CHECK(t.chars[2].colour == Colour{0, 255, 0, 128});
    CHECK(t.chars[3].colour == Colour{255, 0, 0, 255});
    CHECK(t.chars[4].colour == Colour{1, 2, 3, 255});
    CHECK(t.chars[4].wave == 0.0f);
    CHECK(t.chars[5].wave == 1.0f);
    CHECK(t.chars[6].wave == 3.0f);
    CHECK(t.chars[7].wave == 1.0f);
    CHECK(t.chars[8].wave == 0.0f);
    CHECK(t.chars[9].c == 0);
    CHECK(t.chars[9].icon == "key");
    CHECK(t.chars[10].c == U'j');
    CHECK(t.chars[10].pauseMs == 200);
    CHECK(t.chars[11].c == U'[');
    // A malformed colour stays as text.
    CHECK(plainText(parseRichText("[c=#zz0000]x")) == U"[c=#zz0000]x");
    CHECK(plainText(parseRichText("open [c=#ffffff")) == U"open [c=#ffffff");
}

TEST_CASE("rich text: layout wraps at spaces and places icons on the baseline") {
    const FontFace font = testFont();
    const IconSet icons{{"key", {.texture = 9, .src = {0, 0, 6, 4}}}};
    const RichText t = parseRichText("ab cd [icon=key] ef");
    const RichLayout all = layoutRichText(font, icons, t, {10, 20});
    CHECK(all.lines == 1);
    REQUIRE(all.glyphs.size() == 7);
    CHECK(all.glyphs[0].dst == glm::ivec4{10, 20, 3, 5});
    CHECK(all.glyphs[1].dst == glm::ivec4{14, 20, 3, 5});
    CHECK(all.glyphs[2].dst == glm::ivec4{22, 20, 3, 5}); // after a space
    // The icon sits on the baseline (base 5, 4 high) and advances its width + 1.
    CHECK(all.glyphs[4].dst == glm::ivec4{34, 21, 6, 4});
    CHECK(all.glyphs[4].texture == 9);
    CHECK(all.glyphs[5].dst == glm::ivec4{45, 20, 3, 5});
    CHECK(all.size == glm::ivec2{42, 7});

    // 15 pixels: "ab cd" is 19 wide, so "cd" moves to the next line, the space swallowed.
    const RichLayout wrapped = layoutRichText(font, icons, parseRichText("ab cd ef"), {0, 0}, 15);
    CHECK(wrapped.lines == 3);
    CHECK(wrapped.glyphs[2].dst == glm::ivec4{0, 7, 3, 5});
    CHECK(wrapped.glyphs[4].dst == glm::ivec4{0, 14, 3, 5});
    CHECK(wrapped.size == glm::ivec2{7, 21});
    // A word wider than the width stays on its line.
    CHECK(layoutRichText(font, icons, parseRichText("abcdefgh"), {0, 0}, 8).lines == 1);
}

TEST_CASE("rich text: waves move whole pixels, revealed glyphs only") {
    const FontFace font = testFont();
    const RichLayout layout =
        layoutRichText(font, {}, parseRichText("[wave=2]abcd[/wave]e"), {0, 0});
    DrawList list;
    drawRichText(list, layout, 3, 0.0f);
    REQUIRE(list.quads().size() == 3);
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(list.quads()[i].dst.y == waveOffset(2.0f, i, 0.0f));
        CHECK(std::abs(list.quads()[i].dst.y) <= 2);
    }
    CHECK(waveOffset(0.0f, 3, 1.7f) == 0);
    // The wave travels: neighbours differ somewhere in a cycle, and it repeats every 0.9 s.
    CHECK(waveOffset(2.0f, 0, 0.0f) != waveOffset(2.0f, 1, 0.0f));
    CHECK(waveOffset(2.0f, 4, 0.3f) == waveOffset(2.0f, 4, 1.2f));
}

TEST_CASE("typewriter: rate, punctuation pauses, markup pauses and events") {
    Typewriter tw({.charsPerSecond = 10.0f, .sentencePauseMs = 500, .commaPauseMs = 200});
    tw.start(parseRichText("Hi. A,[pause=300]b"));
    // 0.1 s per character.
    auto events = tw.update(0.25f);
    REQUIRE(events.size() == 2);
    CHECK(events[0].c == U'H');
    CHECK(events[1].index == 1);
    CHECK(tw.visible() == 2);
    tw.update(0.05f); // 0.30 s: '.'
    CHECK(tw.visible() == 3);
    tw.update(0.10f); // 0.40 s: the space waits 0.1 + 0.5 after the sentence end
    CHECK(tw.visible() == 3);
    tw.update(0.50f); // 0.90 s
    CHECK(tw.visible() == 4);
    tw.update(0.10f); // 1.00 s: 'A'
    tw.update(0.10f); // 1.10 s: ','
    CHECK(tw.visible() == 6);
    // 'b' follows the comma directly (no space, so no clause pause) but waits 0.3 s of markup.
    tw.update(0.35f);
    CHECK(tw.visible() == 6);
    events = tw.update(0.05f);
    REQUIRE(events.size() == 1);
    CHECK(events[0].c == U'b');
    CHECK(tw.done());
    CHECK(tw.update(1.0f).empty());

    // Fixed steps reveal the same as one big step, and finish() shows everything.
    Typewriter a, b;
    const RichText long_ = parseRichText("The quick brown fox, jumps. Over it!");
    a.start(long_);
    b.start(long_);
    for (int i = 0; i < 30; ++i) a.update(1.0f / 60.0f);
    b.update(0.5f);
    CHECK(a.visible() == b.visible());
    a.finish();
    CHECK(a.done());
    CHECK(a.visible() == long_.chars.size());
}
