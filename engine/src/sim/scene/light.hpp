#pragma once

// Point and spot lights (ARCHITECTURE.md §9.7, roadmap M5.4). A Light on an entity with a
// Transform shines from its position with a windowed smooth falloff that reaches zero at
// `radius`; a spot light also fades outside its cone around `direction`. Colours are sRGB like
// the art (alpha unused), scaled by intensity in linear space. Flicker dims the light by up to
// `flicker` with smooth value noise at about `flickerHz`, seeded per entity and driven by the
// fixed-step clock, so frames stay reproducible. Lights shine in lit environments only
// (Environment::lit); up to 128 are visible at once.

#include "sim/scene/reflect.hpp"

#include <glm/ext/vector_uint4_sized.hpp>
#include <glm/vec3.hpp>

#include <cstdint>

namespace obskur::scene {

enum class LightKind : std::uint8_t { Point = 0, Spot = 1 };

struct Light {
    LightKind kind = LightKind::Point;
    glm::u8vec4 color{255, 190, 120, 255};
    float intensity = 1.0f;
    float radius = 64.0f;
    glm::vec3 direction{0.0f, 0.0f, -1.0f}; // spot: the cone's axis
    float coneDegrees = 30.0f;              // spot: the cone's half angle
    float softness = 0.3f;                  // spot: the fraction of the cone that fades
    float flicker = 0.0f;                   // 0 steady … 1 flickers down to black
    float flickerHz = 6.0f;
    bool enabled = true;
};
OBSKUR_COMPONENT(Light, kind, color, intensity, radius, direction, coneDegrees, softness, flicker,
                 flickerHz, enabled)

// The brightness factor of a flickering light at `seconds` (1 when it does not flicker).
float flickerScale(const Light& light, std::uint32_t seed, double seconds);

// Registers Light and LightKind with entt::meta (Scene's constructor calls it).
void registerLightComponents();

} // namespace obskur::scene
