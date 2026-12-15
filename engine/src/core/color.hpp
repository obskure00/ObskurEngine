#pragma once

// Colour spaces (ARCHITECTURE.md §9.11, roadmap M7.1): the exact piecewise sRGB transfer
// functions and OKLab (Björn Ottosson, 2020), the perceptual space the palette LUT matches in.
// Pure functions; render/palette.cpp holds the matching GLSL, which the render tests check
// against these on a real GPU.

#include <glm/vec3.hpp>

namespace obskur::color {

// sRGB-encoded [0, 1] → linear, and back (clamped to [0, 1]).
float srgbDecode(float c);
float srgbEncode(float l);
glm::vec3 srgbDecode(glm::vec3 c);
glm::vec3 srgbEncode(glm::vec3 l);

// Linear sRGB → OKLab (L in [0, 1] for in-gamut colours, a and b around ±0.4), and back.
glm::vec3 linearToOklab(glm::vec3 rgb);
glm::vec3 oklabToLinear(glm::vec3 lab);

} // namespace obskur::color
