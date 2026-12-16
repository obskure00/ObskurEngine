#include "ui/rich_text.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>

namespace obskur::ui {
namespace {

std::optional<Colour> parseHex(std::string_view s) {
    if (!s.empty() && s.front() == '#') s.remove_prefix(1);
    if (s.size() != 6 && s.size() != 8) return std::nullopt;
    Colour c{0, 0, 0, 255};
    for (std::size_t i = 0; i < s.size() / 2; ++i) {
        unsigned v = 0;
        const auto r = std::from_chars(s.data() + i * 2, s.data() + i * 2 + 2, v, 16);
        if (r.ec != std::errc{} || r.ptr != s.data() + i * 2 + 2) return std::nullopt;
        c[static_cast<glm::length_t>(i)] = static_cast<std::uint8_t>(v);
    }
    return c;
}

std::optional<float> parseNumber(std::string_view s) {
    // strtof rather than from_chars: Apple's libc++ has no floating-point from_chars.
    if (s.empty()) return std::nullopt;
    const std::string text(s);
    char* end = nullptr;
    const float v = std::strtof(text.c_str(), &end);
    if (end != text.c_str() + text.size()) return std::nullopt;
    return v;
}

bool isSentenceEnd(char32_t c) {
    return c == U'.' || c == U'!' || c == U'?';
}
bool isComma(char32_t c) {
    return c == U',' || c == U';' || c == U':';
}

} // namespace

RichText parseRichText(std::string_view markup, Colour defaultColour) {
    RichText out;
    std::vector<Colour> colours{defaultColour};
    std::vector<float> waves{0.0f};
    int pending = 0;
    const auto push = [&](char32_t c, std::string icon) {
        out.chars.push_back({.c = c,
                             .icon = std::move(icon),
                             .colour = colours.back(),
                             .wave = waves.back(),
                             .pauseMs = pending});
        pending = 0;
    };
    const auto pushText = [&](std::string_view text) {
        for (const char32_t c : decodeUtf8(text)) push(c, {});
    };

    std::size_t i = 0;
    while (i < markup.size()) {
        const std::size_t open = markup.find('[', i);
        if (open == std::string_view::npos) {
            pushText(markup.substr(i));
            break;
        }
        pushText(markup.substr(i, open - i));
        if (open + 1 < markup.size() && markup[open + 1] == '[') {
            push(U'[', {});
            i = open + 2;
            continue;
        }
        const std::size_t close = markup.find(']', open);
        if (close == std::string_view::npos) {
            pushText(markup.substr(open));
            break;
        }
        const std::string_view tag = markup.substr(open + 1, close - open - 1);
        const std::size_t eq = tag.find('=');
        const std::string_view name = tag.substr(0, eq);
        const std::string_view value =
            eq == std::string_view::npos ? std::string_view{} : tag.substr(eq + 1);
        bool known = true;
        if (name == "c" && !value.empty()) {
            if (const auto c = parseHex(value)) {
                colours.push_back(*c);
            } else {
                known = false;
            }
        } else if (name == "/c" && value.empty()) {
            if (colours.size() > 1) colours.pop_back();
        } else if (name == "wave") {
            const auto amplitude = value.empty() ? std::optional<float>(1.0f) : parseNumber(value);
            if (amplitude) {
                waves.push_back(*amplitude);
            } else {
                known = false;
            }
        } else if (name == "/wave" && value.empty()) {
            if (waves.size() > 1) waves.pop_back();
        } else if (name == "icon" && !value.empty()) {
            push(0, std::string(value));
        } else if (name == "pause" && !value.empty()) {
            if (const auto ms = parseNumber(value)) {
                pending += static_cast<int>(*ms);
            } else {
                known = false;
            }
        } else {
            known = false;
        }
        if (!known) pushText(markup.substr(open, close - open + 1));
        i = close + 1;
    }
    return out;
}

std::u32string plainText(const RichText& text) {
    std::u32string out;
    for (const RichChar& c : text.chars) {
        if (c.c != 0) out.push_back(c.c);
    }
    return out;
}

RichLayout layoutRichText(const FontFace& face, const IconSet& icons, const RichText& text,
                          glm::ivec2 pos, int maxWidth) {
    RichLayout out;
    if (!face || text.chars.empty()) return out;
    const Font& font = *face.font;

    // Advances first, so wrapping can look ahead a word.
    const std::size_t n = text.chars.size();
    std::vector<int> advance(n, 0);
    std::vector<const Icon*> icon(n, nullptr);
    for (std::size_t i = 0; i < n; ++i) {
        const RichChar& rc = text.chars[i];
        if (rc.c == 0) {
            const auto it = icons.find(rc.icon);
            if (it != icons.end()) {
                icon[i] = &it->second;
                advance[i] = it->second.src.z + 1;
            }
        } else if (const Glyph* g = font.glyph(rc.c)) {
            advance[i] = g->advance;
            if (i > 0 && text.chars[i - 1].c != 0)
                advance[i - 1] += font.kern(text.chars[i - 1].c, rc.c);
        }
    }

    glm::ivec2 pen = pos;
    int lineRight = pos.x;
    int widest = 0;
    out.lines = 1;
    const auto newLine = [&] {
        widest = std::max(widest, lineRight - pos.x);
        pen = {pos.x, pen.y + font.lineHeight};
        lineRight = pos.x;
        ++out.lines;
    };
    for (std::size_t i = 0; i < n; ++i) {
        const RichChar& rc = text.chars[i];
        if (rc.c == U'\n') {
            newLine();
            continue;
        }
        if (rc.c == U' ' && maxWidth > 0) {
            // Wrap here when the next word would not fit.
            int word = 0;
            for (std::size_t j = i + 1;
                 j < n && text.chars[j].c != U' ' && text.chars[j].c != U'\n'; ++j) {
                word += advance[j];
            }
            if (pen.x + advance[i] + word - pos.x > maxWidth + 1 && pen.x > pos.x) {
                newLine();
                continue; // the space is swallowed by the break
            }
        }
        if (icon[i] != nullptr) {
            const Icon& ic = *icon[i];
            const glm::ivec4 dst{pen.x, pen.y + font.base - ic.src.w, ic.src.z, ic.src.w};
            out.glyphs.push_back({.index = i,
                                  .dst = dst,
                                  .src = ic.src,
                                  .texture = ic.texture,
                                  .colour = kWhite,
                                  .wave = rc.wave});
            lineRight = std::max(lineRight, pen.x + ic.src.z);
        } else if (const Glyph* g = rc.c != 0 ? font.glyph(rc.c) : nullptr) {
            if (g->src.z > 0 && g->src.w > 0) {
                out.glyphs.push_back(
                    {.index = i,
                     .dst = {pen.x + g->offset.x, pen.y + g->offset.y, g->src.z, g->src.w},
                     .src = g->src,
                     .texture = face.texture,
                     .colour = rc.colour,
                     .wave = rc.wave});
                lineRight = std::max(lineRight, pen.x + g->offset.x + g->src.z);
            } else {
                lineRight = std::max(lineRight, pen.x + g->advance);
            }
        }
        pen.x += advance[i];
    }
    widest = std::max(widest, lineRight - pos.x);
    out.size = {widest, out.lines * font.lineHeight};
    return out;
}

int waveOffset(float amplitude, std::size_t index, float seconds) {
    if (amplitude == 0.0f) return 0;
    // One cycle per 0.9 s, travelling along the text an eighth of a cycle per character.
    constexpr float kTwoPi = 6.28318530718f;
    const float phase = seconds / 0.9f - float(index % 1024) / 8.0f;
    return static_cast<int>(std::lround(amplitude * std::sin(kTwoPi * phase)));
}

void drawRichText(DrawList& list, const RichLayout& layout, std::size_t visible, float seconds) {
    for (const RichGlyph& g : layout.glyphs) {
        if (g.index >= visible) continue;
        glm::ivec4 dst = g.dst;
        dst.y += waveOffset(g.wave, g.index, seconds);
        list.quad({.dst = dst, .src = g.src, .colour = g.colour, .texture = g.texture});
    }
}

void Typewriter::start(const RichText& text) {
    chars_.clear();
    pauses_.clear();
    for (const RichChar& c : text.chars) {
        chars_.push_back(c.c);
        pauses_.push_back(c.pauseMs);
    }
    count_ = chars_.size();
    visible_ = 0;
    clock_ = 0.0f;
    events_.clear();
}

float Typewriter::delayBefore(std::size_t index) const {
    float delay = settings_.charsPerSecond > 0.0f ? 1.0f / settings_.charsPerSecond : 0.0f;
    delay += float(pauses_[index]) / 1000.0f;
    if (index > 0) {
        const char32_t prev = chars_[index - 1];
        // Punctuation pauses only at the end of a clause (followed by a space or the end).
        const bool clauseEnd = chars_[index] == U' ' || chars_[index] == U'\n';
        if (clauseEnd && isSentenceEnd(prev)) delay += float(settings_.sentencePauseMs) / 1000.0f;
        if (clauseEnd && isComma(prev)) delay += float(settings_.commaPauseMs) / 1000.0f;
    }
    return delay;
}

const std::vector<Typewriter::Event>& Typewriter::update(float dt) {
    events_.clear();
    if (done()) return events_;
    clock_ += dt;
    while (visible_ < count_) {
        const float need = delayBefore(visible_);
        if (clock_ + 1e-6f < need) break;
        clock_ -= need;
        events_.push_back({.index = visible_, .c = chars_[visible_]});
        ++visible_;
    }
    if (done()) clock_ = 0.0f;
    return events_;
}

void Typewriter::finish() {
    events_.clear();
    visible_ = count_;
    clock_ = 0.0f;
}

} // namespace obskur::ui
