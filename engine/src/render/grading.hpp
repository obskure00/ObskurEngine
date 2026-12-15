#pragma once

// Colour grading LUTs (ARCHITECTURE.md §9.11, roadmap M7.2): 3D LUTs authored as strip images,
// N tiles of N × N side by side (the standard 1024 × 32 strip for N = 32). Tile b holds blue
// b/(N−1); within it, column r holds red r/(N−1) and row g (from the top) green g/(N−1). The
// resolve samples them with exact trilinear interpolation, so an identity LUT leaves 8-bit
// colours unchanged.

#include "sim/assets/image.hpp"

#include <glm/vec4.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace obskur::render {

inline constexpr int kGradingLutSize = 32;

struct GradingLut {
    int size = 0;                   // N
    std::vector<glm::u8vec4> texels; // x (red) fastest, then y (green), then z (blue)
};

// The identity strip: every texel maps to its own colour (round(i · 255 / (N − 1))).
assets::Image identityLutStrip(int size = kGradingLutSize);

// Unpacks a strip into 3D texels. A strip is N² × N for N in 2–64; otherwise nullopt with the
// reason in *error.
std::optional<GradingLut> lutFromStrip(const assets::Image& strip, std::string* error = nullptr);

} // namespace obskur::render
