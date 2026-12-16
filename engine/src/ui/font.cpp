#include "ui/font.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <format>

namespace obskur::ui {
namespace {

std::uint64_t pairKey(char32_t a, char32_t b) {
    return (std::uint64_t(a) << 32) | std::uint64_t(b);
}

// key=value pairs of one BMFont line; values may be quoted.
std::unordered_map<std::string, std::string> fields(std::string_view line) {
    std::unordered_map<std::string, std::string> out;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && line[i] == ' ') ++i;
        const std::size_t keyStart = i;
        while (i < line.size() && line[i] != '=' && line[i] != ' ') ++i;
        if (i >= line.size() || line[i] != '=') continue;
        const std::string key(line.substr(keyStart, i - keyStart));
        ++i;
        std::string value;
        if (i < line.size() && line[i] == '"') {
            const std::size_t end = line.find('"', i + 1);
            value = std::string(line.substr(
                i + 1, end == std::string_view::npos ? std::string_view::npos : end - i - 1));
            i = end == std::string_view::npos ? line.size() : end + 1;
        } else {
            const std::size_t start = i;
            while (i < line.size() && line[i] != ' ') ++i;
            value = std::string(line.substr(start, i - start));
        }
        out[key] = value;
    }
    return out;
}

int number(const std::unordered_map<std::string, std::string>& f, const char* key) {
    const auto it = f.find(key);
    if (it == f.end()) return 0;
    int v = 0;
    std::from_chars(it->second.data(), it->second.data() + it->second.size(), v);
    return v;
}

} // namespace

const Glyph* Font::glyph(char32_t c) const {
    const auto it = glyphs.find(c);
    return it == glyphs.end() ? nullptr : &it->second;
}

int Font::kern(char32_t first, char32_t second) const {
    if (kerning.empty()) return 0;
    const auto it = kerning.find(pairKey(first, second));
    return it == kerning.end() ? 0 : it->second;
}

void Font::setKern(char32_t first, char32_t second, int amount) {
    kerning[pairKey(first, second)] = amount;
}

std::optional<Font> parseBmFont(std::string_view text, std::string* error) {
    Font font;
    bool common = false;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const std::size_t space = line.find(' ');
        const std::string_view tag = line.substr(0, space);
        const auto f =
            fields(space == std::string_view::npos ? std::string_view{} : line.substr(space + 1));
        if (tag == "common") {
            font.lineHeight = number(f, "lineHeight");
            font.base = number(f, "base");
            common = true;
        } else if (tag == "page") {
            if (number(f, "id") == 0 && f.contains("file")) font.image = f.at("file");
        } else if (tag == "char") {
            if (number(f, "page") != 0) continue;
            font.glyphs[char32_t(number(f, "id"))] = {
                .src = {number(f, "x"), number(f, "y"), number(f, "width"), number(f, "height")},
                .offset = {number(f, "xoffset"), number(f, "yoffset")},
                .advance = number(f, "xadvance")};
        } else if (tag == "kerning") {
            font.setKern(char32_t(number(f, "first")), char32_t(number(f, "second")),
                         number(f, "amount"));
        }
    }
    if (!common || font.lineHeight <= 0) {
        if (error) *error = "BMFont: no common line with a lineHeight";
        return std::nullopt;
    }
    if (font.glyphs.empty()) {
        if (error) *error = "BMFont: no characters";
        return std::nullopt;
    }
    return font;
}

std::string gridFontImage(std::string_view json) {
    const auto j = nlohmann::json::parse(json, nullptr, false);
    if (!j.is_object()) return {};
    return j.value("image", std::string{});
}

std::optional<Font> parseGridFont(std::string_view json, const assets::Image& image,
                                  std::string* error) {
    const auto fail = [error](std::string message) -> std::optional<Font> {
        if (error) *error = "grid font: " + message;
        return std::nullopt;
    };
    const auto j = nlohmann::json::parse(json, nullptr, false);
    if (!j.is_object()) return fail("not a JSON object");
    if (j.value("type", std::string{"grid"}) != "grid") return fail("type is not grid");
    const auto cell = j.value("cell", std::vector<int>{});
    if (cell.size() != 2 || cell[0] <= 0 || cell[1] <= 0) return fail("cell must be [w, h]");
    const int first = j.value("first", 32);
    const int columns = j.value("columns", image.width / cell[0]);
    if (columns <= 0) return fail("no columns");
    const int rows = image.height / cell[1];
    const int count = j.value("count", columns * rows);
    const int spacing = j.value("spacing", 1);

    Font font;
    font.image = j.value("image", std::string{});
    font.lineHeight = j.value("lineHeight", cell[1]);
    font.base = j.value("base", cell[1]);
    for (int i = 0; i < count; ++i) {
        const glm::ivec2 corner{(i % columns) * cell[0], (i / columns) * cell[1]};
        if (corner.y + cell[1] > image.height || corner.x + cell[0] > image.width) break;
        // The glyph's width: up to its rightmost opaque column.
        int width = 0;
        for (int x = 0; x < cell[0]; ++x) {
            for (int y = 0; y < cell[1]; ++y) {
                if (image.at(corner.x + x, corner.y + y).a > 0) {
                    width = x + 1;
                    break;
                }
            }
        }
        const char32_t c = char32_t(first + i);
        if (width == 0 && c != U' ') continue; // an empty cell: the font lacks it
        font.glyphs[c] = {.src = {corner.x, corner.y, width, cell[1]},
                          .advance =
                              width == 0 ? j.value("spaceAdvance", cell[0] / 2) : width + spacing};
    }
    if (j.contains("kerning")) {
        for (const auto& k : j["kerning"]) {
            if (!k.is_array() || k.size() != 3) return fail("kerning entries are [a, b, n]");
            const auto a = decodeUtf8(k[0].get<std::string>());
            const auto b = decodeUtf8(k[1].get<std::string>());
            if (a.size() != 1 || b.size() != 1) return fail("kerning pairs are single characters");
            font.setKern(a[0], b[0], k[2].get<int>());
        }
    }
    if (font.glyphs.empty()) return fail("no glyphs");
    return font;
}

std::u32string decodeUtf8(std::string_view text) {
    std::u32string out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size()) {
        const auto b = static_cast<unsigned char>(text[i]);
        int extra = 0;
        char32_t c = 0;
        if (b < 0x80) {
            c = b;
        } else if ((b & 0xE0) == 0xC0) {
            c = b & 0x1Fu;
            extra = 1;
        } else if ((b & 0xF0) == 0xE0) {
            c = b & 0x0Fu;
            extra = 2;
        } else if ((b & 0xF8) == 0xF0) {
            c = b & 0x07u;
            extra = 3;
        } else {
            out.push_back(U'�');
            ++i;
            continue;
        }
        bool ok = true;
        for (int k = 1; ok && k <= extra; ++k) {
            if (i + std::size_t(k) >= text.size()) {
                ok = false;
                break;
            }
            const auto n = static_cast<unsigned char>(text[i + std::size_t(k)]);
            if ((n & 0xC0) != 0x80) ok = false;
            c = (c << 6) | (n & 0x3Fu);
        }
        if (!ok) {
            out.push_back(U'�');
            ++i;
            continue;
        }
        out.push_back(c);
        i += std::size_t(extra) + 1;
    }
    return out;
}

glm::ivec2 layoutText(const Font& font, glm::ivec2 pos, std::string_view text,
                      std::vector<GlyphQuad>* out) {
    const std::u32string chars = decodeUtf8(text);
    glm::ivec2 pen = pos;
    int widest = 0;
    int lineRight = pos.x; // the right edge of the line's ink (or spaces), without spacing
    int lines = chars.empty() ? 0 : 1;
    char32_t previous = 0;
    for (const char32_t c : chars) {
        if (c == U'\n') {
            widest = std::max(widest, lineRight - pos.x);
            pen = {pos.x, pen.y + font.lineHeight};
            lineRight = pos.x;
            ++lines;
            previous = 0;
            continue;
        }
        const Glyph* g = font.glyph(c);
        if (g == nullptr) continue;
        if (previous != 0) pen.x += font.kern(previous, c);
        if (g->src.z > 0 && g->src.w > 0) {
            if (out != nullptr) {
                out->push_back(
                    {.dst = {pen.x + g->offset.x, pen.y + g->offset.y, g->src.z, g->src.w},
                     .src = g->src});
            }
            lineRight = std::max(lineRight, pen.x + g->offset.x + g->src.z);
        } else {
            lineRight = std::max(lineRight, pen.x + g->advance);
        }
        pen.x += g->advance;
        previous = c;
    }
    widest = std::max(widest, lineRight - pos.x);
    return {widest, lines * font.lineHeight};
}

std::u32string missingGlyphs(const Font& font, std::string_view text) {
    std::u32string out;
    for (const char32_t c : decodeUtf8(text)) {
        if (c == U'\n' || font.glyph(c) != nullptr) continue;
        if (out.find(c) == std::u32string::npos) out += c;
    }
    return out;
}

} // namespace obskur::ui
