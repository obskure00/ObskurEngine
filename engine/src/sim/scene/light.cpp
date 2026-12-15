#include "sim/scene/light.hpp"

#include <cmath>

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

void registerLightComponents() {
    registerComponent<Light>();
    registerEnum<LightKind>("LightKind", {{"Point", LightKind::Point}, {"Spot", LightKind::Spot}});
}

} // namespace obskur::scene
