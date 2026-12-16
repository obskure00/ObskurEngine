#pragma once

// Rich text and the typewriter (ARCHITECTURE.md §12, roadmap M9.4).
//
// Markup, in square brackets:
//   [c=#rrggbb] or [c=#rrggbbaa] ... [/c]   colour (nested; [/c] returns to the outer one)
//   [wave] or [wave=amplitude] ... [/wave]  characters bob (1 pixel by default) up and down in a
//   travelling wave [icon=name]                             an inline icon from the IconSet, on the
//   baseline [pause=ms]                              the typewriter waits before the next character
//   [[                                      a literal '['
// Anything else in brackets is kept as text, so a typo shows instead of vanishing.
//
// Layout wraps at spaces to a width and places every character and icon on whole pixels; the
// draw call reveals the first `visible` of them and offsets waving ones by whole pixels from a
// time in seconds, so a frame depends only on the step count. The Typewriter reveals characters
// at a rate with pauses after punctuation and emits an event per revealed character (for blips).

#include "ui/draw_list.hpp"
#include "ui/font.hpp"

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::ui {

struct Icon {
    TextureId texture = kWhiteTexture;
    glm::ivec4 src{0, 0, 0, 0};
};
using IconSet = std::map<std::string, Icon, std::less<>>;

// One character (or icon) of parsed rich text.
struct RichChar {
    char32_t c = 0;           // the character; 0 for an icon
    std::string icon;         // the icon's name
    Colour colour = kWhite;
    float wave = 0.0f;        // amplitude in pixels; 0: still
    int pauseMs = 0;          // the typewriter waits this long before revealing it
};

struct RichText {
    std::vector<RichChar> chars;
};

// Parses markup. defaultColour is the colour outside any [c] tag.
RichText parseRichText(std::string_view markup, Colour defaultColour = kWhite);
// The text without markup (icons left out).
std::u32string plainText(const RichText& text);

// One placed character or icon. index is its position in RichText::chars.
struct RichGlyph {
    std::size_t index = 0;
    glm::ivec4 dst{0, 0, 0, 0};
    glm::ivec4 src{0, 0, 0, 0};
    TextureId texture = kWhiteTexture;
    Colour colour = kWhite;
    float wave = 0.0f;
};

struct RichLayout {
    std::vector<RichGlyph> glyphs; // characters with nothing to draw (spaces) are left out
    glm::ivec2 size{0, 0};
    int lines = 0;
};

// Lays the text out from pos (its first line's top-left), wrapping at spaces so no line is
// wider than maxWidth (0: no wrapping; a single word wider than maxWidth stays on its line).
RichLayout layoutRichText(const FontFace& face, const IconSet& icons, const RichText& text,
                          glm::ivec2 pos, int maxWidth = 0);

// The wave's offset in whole pixels for character index at time seconds.
int waveOffset(float amplitude, std::size_t index, float seconds);

// Draws the glyphs whose index is below visible (all by default), waving at time seconds.
void drawRichText(DrawList& list, const RichLayout& layout, std::size_t visible = SIZE_MAX,
                  float seconds = 0.0f);

struct TypewriterSettings {
    float charsPerSecond = 40.0f;
    int sentencePauseMs = 250; // after . ! ?
    int commaPauseMs = 100;    // after , ; :
};

// Reveals rich text character by character. update() advances by dt seconds and returns the
// characters revealed in that time (for blips and other per-character events).
class Typewriter {
public:
    struct Event {
        std::size_t index = 0;
        char32_t c = 0; // 0 for an icon
    };

    Typewriter() = default;
    explicit Typewriter(TypewriterSettings settings) : settings_(settings) {}

    void start(const RichText& text);
    const std::vector<Event>& update(float dt);
    // Reveals everything at once (a confirm press while typing).
    void finish();

    std::size_t visible() const { return visible_; }
    bool done() const { return visible_ >= count_; }
    TypewriterSettings& settings() { return settings_; }

private:
    float delayBefore(std::size_t index) const;

    TypewriterSettings settings_{};
    std::vector<char32_t> chars_;
    std::vector<int> pauses_;
    std::size_t count_ = 0;
    std::size_t visible_ = 0;
    float clock_ = 0.0f; // seconds banked toward the next character
    std::vector<Event> events_;
};

} // namespace obskur::ui
