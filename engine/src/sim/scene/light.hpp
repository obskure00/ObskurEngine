#pragma once

// Point and spot lights (ARCHITECTURE.md §9.7, roadmap M5.4). A Light on an entity with a
// Transform shines from its position with a windowed smooth falloff that reaches zero at
// `radius`; a spot light also fades outside its cone around `direction`. Colours are sRGB like
// the art (alpha unused), scaled by intensity in linear space. Flicker dims the light by up to
// `flicker` with smooth value noise at about `flickerHz`, seeded per entity and driven by the
// fixed-step clock, so frames stay reproducible. Lights shine in lit environments only
// (Environment::lit); up to 128 are visible at once.

#include "sim/scene/components.hpp"
#include "sim/scene/reflect.hpp"

#include <glm/ext/vector_uint4_sized.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <optional>
#include <string_view>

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
    bool shadows = false; // opt-in: ray-marched through the shadow heightfield (§9.8, M6.4)
    bool enabled = true;
    float falloff = 8.0f; // 0 broad … 64 tight, always zero at the radius
};
OBSKUR_COMPONENT(Light, kind, color, intensity, radius, direction, coneDegrees, softness, flicker,
                 flickerHz, shadows, enabled, falloff)

// A light sprite (§9.7, roadmap M5.7): a hand-drawn shape of light, such as the pool of light
// under a glowing tree, added into the light buffer. It is drawn like a Sprite (kind Flat or
// Billboard; the other kinds draw as Billboard) at the entity's foot point, and its texels add
// decode(rgb) × alpha × color × intensity, in linear space, to every lit pixel under it whose
// world height lies within [foot z − below, foot z + above]: a pool on the grass does not paint
// the wall behind it. Banded like every light; lit environments only; up to 128 visible.
struct LightSprite {
    std::uint32_t image = 0; // as Sprite::image
    glm::ivec2 pivot{0, 0};
    glm::ivec2 srcPos{0, 0};
    glm::ivec2 srcSize{0, 0}; // zero: the whole image
    SpriteKind kind = SpriteKind::Flat;
    glm::u8vec4 color{255, 255, 255, 255};
    float intensity = 1.0f;
    float below = 2.0f;
    float above = 2.0f;
    bool enabled = true;
};
OBSKUR_COMPONENT(LightSprite, image, pivot, srcPos, srcSize, kind, color, intensity, below, above,
                 enabled)

// An emitter light from a `light:*` Aseprite slice's user data (§9.7, §13.2): whitespace-
// separated `key=value` items, `color=#rrggbb` (or #rrggbbaa), `radius`, `intensity`, `flicker`,
// `flickerHz` `shadows` (0/1), `falloff` (0–64) and `height`. Missing keys keep the Light defaults;
// height (pixels above the foot) is nullopt unless given, in which case the slice's own pivot sets
// it. nullopt for an item that is not `key=value`, an unknown key or a bad number.
struct EmitterLight {
    Light light;
    std::optional<float> height;
};
std::optional<EmitterLight> parseEmitterLight(std::string_view data);

// The brightness factor of a flickering light at `seconds` (1 when it does not flicker).
float flickerScale(const Light& light, std::uint32_t seed, double seconds);

// Registers Light, LightKind and LightSprite with entt::meta (Scene's constructor calls it).
void registerLightComponents();

} // namespace obskur::scene
