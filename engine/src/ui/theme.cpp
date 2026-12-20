#include "ui/theme.hpp"

#include <nlohmann/json.hpp>

#include <charconv>

namespace obskur::ui {

std::optional<Colour> parseColour(std::string_view s) {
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

Colour Theme::colour(std::string_view name, Colour fallback) const {
    if (highContrast) {
        if (name == "textDisabled") return {200, 205, 214, 255};
        if (name == "title" || name == "accent") return {255, 231, 96, 255};
        if (name == "text" || name == "textFocused") return kWhite;
    }
    const auto it = colours.find(name);
    return it == colours.end() ? fallback : it->second;
}

const ThemeSlice* Theme::slice(std::string_view name) const {
    const auto it = slices.find(name);
    return it == slices.end() ? nullptr : &it->second;
}

const ThemeIcon* Theme::icon(std::string_view name) const {
    const auto it = icons.find(name);
    return it == icons.end() ? nullptr : &it->second;
}

void Theme::drawSlice(DrawList& list, std::string_view name, const Rect& r, Colour fallback) const {
    if (highContrast) {
        if (name == "track" || name == "fill") {
            list.rect(r, name == "track" ? Colour{94, 102, 120, 255} : Colour{255, 231, 96, 255});
            return;
        }
        const bool focused = name.ends_with(".focused");
        const Colour base = name == "tab.active" ? Colour{54, 59, 77, 255} : Colour{0, 0, 0, 255};
        list.rect(r, focused ? Colour{12, 60, 115, 255} : base);
        list.frame(r, focused ? Colour{255, 231, 96, 255} : Colour{155, 172, 196, 255});
        return;
    }
    if (const ThemeSlice* s = slice(name)) {
        list.nineSlice(s->texture, s->slice, r);
        return;
    }
    list.rect(r, fallback);
    if (const auto it = colours.find("frame"); it != colours.end() && fallback.a > 0) {
        list.frame(r, it->second);
    }
}

std::optional<Theme> parseTheme(std::string_view text, std::string* error) {
    const auto fail = [error](std::string message) -> std::optional<Theme> {
        if (error) *error = "theme: " + message;
        return std::nullopt;
    };
    const auto j = nlohmann::json::parse(text, nullptr, false);
    if (!j.is_object()) return fail("not a JSON object");
    Theme theme;
    theme.fontPath = j.value("font", std::string{});
    theme.image = j.value("image", std::string{});
    theme.padding = j.value("padding", theme.padding);
    theme.gap = j.value("gap", theme.gap);
    const auto rect = [](const nlohmann::json& v) -> std::optional<glm::ivec4> {
        if (!v.is_array() || v.size() != 4) return std::nullopt;
        for (const auto& n : v) {
            if (!n.is_number_integer()) return std::nullopt;
        }
        return glm::ivec4{v[0].get<int>(), v[1].get<int>(), v[2].get<int>(), v[3].get<int>()};
    };
    if (j.contains("colours")) {
        for (const auto& [name, value] : j["colours"].items()) {
            const auto c = value.is_string() ? parseColour(value.get<std::string>()) : std::nullopt;
            if (!c) return fail("colour " + name + " is not #rrggbb(aa)");
            theme.colours[name] = *c;
        }
    }
    if (j.contains("slices")) {
        for (const auto& [name, value] : j["slices"].items()) {
            const auto src =
                value.is_object() && value.contains("src") ? rect(value["src"]) : std::nullopt;
            if (!src) return fail("slice " + name + " needs src [x, y, w, h]");
            ThemeSlice s;
            s.image = value.value("image", std::string{});
            s.slice.src = *src;
            if (value.contains("border")) {
                const auto b = rect(value["border"]);
                if (!b) return fail("slice " + name + ": border is [left, top, right, bottom]");
                s.slice.border = {b->x, b->y, b->z, b->w};
            }
            s.slice.centre = value.value("centre", true);
            theme.slices[name] = s;
        }
    }
    if (j.contains("icons")) {
        for (const auto& [name, value] : j["icons"].items()) {
            ThemeIcon icon;
            const auto src = value.is_object()
                                 ? (value.contains("src") ? rect(value["src"]) : std::nullopt)
                                 : rect(value);
            if (!src) return fail("icon " + name + " needs [x, y, w, h]");
            icon.src = *src;
            if (value.is_object()) icon.image = value.value("image", std::string{});
            theme.icons[name] = icon;
        }
    }
    if (j.contains("sounds")) {
        for (const auto& [name, value] : j["sounds"].items()) {
            if (!value.is_string()) return fail("sound " + name + " is not a path");
            theme.sounds[name] = value.get<std::string>();
        }
    }
    return theme;
}

void resolveTheme(Theme& theme, const std::function<TextureId(const std::string&)>& texture,
                  FontFace font) {
    theme.font = std::move(font);
    std::map<std::string, TextureId> loaded;
    const auto get = [&](const std::string& own) {
        const std::string& path = own.empty() ? theme.image : own;
        if (path.empty()) return kWhiteTexture;
        if (const auto it = loaded.find(path); it != loaded.end()) return it->second;
        const TextureId id = texture(path);
        loaded[path] = id;
        return id;
    };
    for (auto& [name, s] : theme.slices) s.texture = get(s.image);
    for (auto& [name, i] : theme.icons) i.texture = get(i.image);
}

} // namespace obskur::ui
