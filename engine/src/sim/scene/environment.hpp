#pragma once

// The scene's environment (ARCHITECTURE.md §7.3, §9.7, roadmap M5.3): the light the lighting
// pass uses. Hemisphere ambient mixes a ground and a sky colour by how far a normal points up;
// the sun (or moon) shines from a direction set by the time of day, with a wrapped Lambert term
// so the light reaches a little past the terminator. Colours are authored in sRGB like the art;
// intensities scale their linear values. Fog, wind, weather, grading and zones join in later
// milestones.
//
// An environment that is not `lit` lights everything with neutral white: the frame is the art
// as drawn (the neutral-light identity, §9.11). Scenes start unlit until they set one.

#include <glm/ext/vector_uint3_sized.hpp>
#include <glm/vec3.hpp>

#include <cstdint>
#include <string>

namespace obskur::scene {

struct Environment {
    bool lit = false;
    // Hours, 0–24. The sun rises in the east at 6, stands in the south at 12 and sets in the
    // west at 18 (x is east, y south, z up).
    float timeOfDay = 12.0f;
    // The sun's elevation at noon, in degrees.
    float noonElevation = 60.0f;

    glm::u8vec3 skyColor{150, 160, 200};
    glm::u8vec3 groundColor{90, 80, 70};
    float ambient = 0.5f;

    glm::u8vec3 sunColor{255, 236, 205};
    float sunIntensity = 1.0f;
    // 0: Lambert, N·L clamped; w > 0 lets the light reach (N·L + w) / (1 + w) ≥ 0.
    float sunWrap = 0.3f;

    // Painterly light banding (§9.7): the light's intensity is quantised to this many bands
    // per unit of light (0: off), after a world-anchored ordered dither of `bandDither` bands.
    int lightBands = 0;
    float bandDither = 1.0f;

    // Sun shadows from the shadow heightfield (§9.8, roadmap M6.4): terrain, cliffs and
    // occluders block the sun, with dithered penumbrae.
    bool terrainShadows = true;

    // Colour grading (§9.11, roadmap M7.2): two LUT strips (asset paths of 1024 × 32 PNGs, see
    // render/grading.hpp; empty: identity) mixed by gradeBlend (0: A alone, 1: B alone).
    std::string gradeLut;
    std::string gradeLutB;
    float gradeBlend = 0.0f;

    // Vignette (§9.11): toward the frame's corners the colour mixes into vignetteColor, up to
    // vignetteStrength (0: off) at the corners, starting at vignetteInner of the way from the
    // centre. The amount is quantised to vignetteBands steps with a world-anchored Bayer dither,
    // so it reads as pixel art.
    float vignetteStrength = 0.0f;
    glm::u8vec3 vignetteColor{0, 0, 0};
    float vignetteInner = 0.45f;
    int vignetteBands = 4;
};

// The direction toward the sun for a time of day (unit length; z < 0 below the horizon).
glm::vec3 sunDirection(const Environment& env);

// The sun's linear colour times its intensity, faded out as it sets (0 below the horizon).
glm::vec3 sunLight(const Environment& env);

// The ambient sky and ground colours, linear, times the ambient intensity.
glm::vec3 skyLight(const Environment& env);
glm::vec3 groundLight(const Environment& env);

// The exact sRGB decode of an 8-bit code (§9.11).
float srgbToLinear(std::uint8_t code);

} // namespace obskur::scene
