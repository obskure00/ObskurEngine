#include "sim/assets/palette.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <format>

namespace obskur::assets {
namespace {

std::string_view trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

bool fail(std::string* error, int line, std::string_view why) {
    if (error != nullptr) *error = std::format("line {}: {}", line, why);
    return false;
}

std::optional<Palette> finish(Palette palette, std::string* error) {
    if (palette.colors.empty()) {
        if (error != nullptr) *error = "the palette has no colours";
        return std::nullopt;
    }
    if (palette.colors.size() > kMaxPaletteColors) {
        if (error != nullptr) {
            *error = std::format("the palette has {} colours; at most {} are supported",
                                 palette.colors.size(), kMaxPaletteColors);
        }
        return std::nullopt;
    }
    return palette;
}

template <typename F>
bool eachLine(std::string_view text, F&& f) {
    int number = 0;
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        const std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        if (!f(trim(line), ++number)) return false;
    }
    return true;
}

} // namespace

bool Palette::contains(glm::u8vec4 c) const {
    return std::any_of(colors.begin(), colors.end(),
                       [c](glm::u8vec3 p) { return p.r == c.r && p.g == c.g && p.b == c.b; });
}

std::optional<Palette> parseHexPalette(std::string_view text, std::string* error) {
    Palette palette;
    const bool ok = eachLine(text, [&](std::string_view line, int number) {
        if (line.empty() || line.starts_with(';') || line.starts_with("//")) return true;
        if (line.starts_with('#')) line.remove_prefix(1);
        if (line.size() != 6) return fail(error, number, "expected six hex digits (rrggbb)");
        std::uint32_t v = 0;
        const auto [ptr, ec] = std::from_chars(line.data(), line.data() + 6, v, 16);
        if (ec != std::errc{} || ptr != line.data() + 6) {
            return fail(error, number, "expected six hex digits (rrggbb)");
        }
        palette.colors.emplace_back(static_cast<std::uint8_t>(v >> 16),
                                    static_cast<std::uint8_t>(v >> 8),
                                    static_cast<std::uint8_t>(v));
        return true;
    });
    if (!ok) return std::nullopt;
    return finish(std::move(palette), error);
}

std::optional<Palette> parseGplPalette(std::string_view text, std::string* error) {
    Palette palette;
    bool header = false;
    const bool ok = eachLine(text, [&](std::string_view line, int number) {
        if (!header) {
            if (line != "GIMP Palette") return fail(error, number, "expected \"GIMP Palette\"");
            header = true;
            return true;
        }
        if (line.empty() || line.starts_with('#') || line.starts_with("Columns:")) return true;
        if (line.starts_with("Name:")) {
            palette.name = std::string(trim(line.substr(5)));
            return true;
        }
        int rgb[3] = {};
        const char* p = line.data();
        const char* end = line.data() + line.size();
        for (int& c : rgb) {
            while (p < end && std::isspace(static_cast<unsigned char>(*p))) ++p;
            const auto [next, ec] = std::from_chars(p, end, c);
            if (ec != std::errc{} || c < 0 || c > 255) {
                return fail(error, number, "expected three values 0-255 (R G B)");
            }
            p = next;
        }
        palette.colors.emplace_back(rgb[0], rgb[1], rgb[2]);
        return true;
    });
    if (!ok) return std::nullopt;
    if (!header) {
        if (error != nullptr) *error = "expected \"GIMP Palette\"";
        return std::nullopt;
    }
    return finish(std::move(palette), error);
}

std::optional<Palette> parsePalette(std::string_view path, std::string_view text,
                                    std::string* error) {
    if (path.ends_with(".hex")) return parseHexPalette(text, error);
    if (path.ends_with(".gpl")) return parseGplPalette(text, error);
    if (error != nullptr) *error = std::format("{}: palettes are .hex or .gpl files", path);
    return std::nullopt;
}

} // namespace obskur::assets
