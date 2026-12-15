#include "sim/scene/environment.hpp"

#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace obskur::scene {
namespace {

glm::vec3 linear(glm::u8vec3 c) {
    return {srgbToLinear(c.r), srgbToLinear(c.g), srgbToLinear(c.b)};
}

} // namespace

float srgbToLinear(std::uint8_t code) {
    const double c = code / 255.0;
    return static_cast<float>(c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4));
}

glm::vec3 sunDirection(const Environment& env) {
    constexpr double pi = std::numbers::pi;
    const double hours = std::fmod(std::fmod(double(env.timeOfDay), 24.0) + 24.0, 24.0);
    // Azimuth from north, clockwise: east (90°) at 6, south at 12, west at 18.
    const double azimuth = (90.0 + (hours - 6.0) * 15.0) * pi / 180.0;
    const double elevation =
        double(env.noonElevation) * pi / 180.0 * std::sin((hours - 6.0) / 12.0 * pi);
    const double flat = std::cos(elevation);
    const glm::dvec3 d{std::sin(azimuth) * flat, -std::cos(azimuth) * flat, std::sin(elevation)};
    return glm::normalize(glm::vec3(d));
}

glm::vec3 sunLight(const Environment& env) {
    // Fade over the last few degrees above the horizon instead of switching off.
    const float z = sunDirection(env).z;
    const float fade = std::clamp(z / 0.1f, 0.0f, 1.0f);
    return linear(env.sunColor) * env.sunIntensity * fade;
}

glm::vec3 skyLight(const Environment& env) {
    return linear(env.skyColor) * env.ambient;
}

glm::vec3 groundLight(const Environment& env) {
    return linear(env.groundColor) * env.ambient;
}

} // namespace obskur::scene
