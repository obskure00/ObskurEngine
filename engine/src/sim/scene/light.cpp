#include "sim/scene/light.hpp"

#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <string>

namespace obskur::scene {
namespace {

// A hash of an integer to [0, 1).
double hash01(std::uint32_t seed, std::int64_t i) {
    std::uint32_t h = seed * 0x9E3779B9u ^ static_cast<std::uint32_t>(i) * 0x85EBCA6Bu;
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    h *= 0x846CA68Bu;
    h ^= h >> 16;
    return static_cast<double>(h) / 4294967296.0;
}

} // namespace

float flickerScale(const Light& light, std::uint32_t seed, double seconds) {
    if (light.flicker <= 0.0f) return 1.0f;
    const double t = seconds * double(light.flickerHz);
    const double i = std::floor(t);
    const double f = t - i;
    const double s = f * f * (3.0 - 2.0 * f);
    const auto n = static_cast<std::int64_t>(i);
    const double noise = hash01(seed, n) + (hash01(seed, n + 1) - hash01(seed, n)) * s;
    return static_cast<float>(1.0 - double(light.flicker) * noise);
}

namespace {

std::optional<float> parseFloat(std::string_view text) {
    // std::from_chars for float is missing on some standard libraries: go through strtof.
    if (text.empty()) return std::nullopt;
    const std::string copy(text);
    char* end = nullptr;
    const float value = std::strtof(copy.c_str(), &end);
    if (end != copy.c_str() + copy.size() || !std::isfinite(value)) return std::nullopt;
    return value;
}

std::optional<glm::u8vec4> parseColor(std::string_view text) {
    if (text.empty() || text[0] != '#' || (text.size() != 7 && text.size() != 9)) {
        return std::nullopt;
    }
    glm::u8vec4 c{0, 0, 0, 255};
    for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
        unsigned value = 0;
        const char* first = text.data() + 1 + i;
        const auto [ptr, ec] = std::from_chars(first, first + 2, value, 16);
        if (ec != std::errc{} || ptr != first + 2) return std::nullopt;
        c[static_cast<glm::length_t>(i / 2)] = static_cast<std::uint8_t>(value);
    }
    return c;
}

} // namespace

std::optional<EmitterLight> parseEmitterLight(std::string_view data) {
    EmitterLight out;
    std::size_t i = 0;
    while (i < data.size()) {
        while (i < data.size() && std::isspace(static_cast<unsigned char>(data[i])) != 0) ++i;
        if (i == data.size()) break;
        std::size_t end = i;
        while (end < data.size() && std::isspace(static_cast<unsigned char>(data[end])) == 0) {
            ++end;
        }
        const std::string_view item = data.substr(i, end - i);
        i = end;
        const std::size_t eq = item.find('=');
        if (eq == std::string_view::npos) return std::nullopt;
        const std::string_view key = item.substr(0, eq);
        const std::string_view value = item.substr(eq + 1);
        if (key == "color") {
            const auto c = parseColor(value);
            if (!c) return std::nullopt;
            out.light.color = *c;
            continue;
        }
        const auto number = parseFloat(value);
        if (!number) return std::nullopt;
        if (key == "radius")
            out.light.radius = *number;
        else if (key == "intensity")
            out.light.intensity = *number;
        else if (key == "flicker")
            out.light.flicker = *number;
        else if (key == "flickerHz")
            out.light.flickerHz = *number;
        else if (key == "falloff" && *number >= 0.f && *number <= 64.f)
            out.light.falloff = *number;
        else if (key == "shadows" && (value == "0" || value == "1"))
            out.light.shadows = value == "1";
        else if (key == "height")
            out.height = *number;
        else
            return std::nullopt;
    }
    return out;
}

void registerLightComponents() {
    registerComponent<Light>();
    registerComponent<LightSprite>();
    markAssetField<LightSprite>("image");
    registerEnum<LightKind>("LightKind", {{"Point", LightKind::Point}, {"Spot", LightKind::Spot}});
}

} // namespace obskur::scene
