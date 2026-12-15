#include "render/grading.hpp"

#include <cmath>
#include <format>

namespace obskur::render {

assets::Image identityLutStrip(int size) {
    assets::Image strip(size * size, size);
    const auto code = [size](int i) {
        return static_cast<std::uint8_t>(std::lround(double(i) * 255.0 / double(size - 1)));
    };
    for (int b = 0; b < size; ++b) {
        for (int g = 0; g < size; ++g) {
            for (int r = 0; r < size; ++r)
                strip.set(b * size + r, g, {code(r), code(g), code(b), 255});
        }
    }
    return strip;
}

std::optional<GradingLut> lutFromStrip(const assets::Image& strip, std::string* error) {
    const int n = strip.height;
    if (n < 2 || n > 64 || strip.width != n * n) {
        if (error != nullptr) {
            *error = std::format("a LUT strip is N² × N pixels for N from 2 to 64 (1024 × 32 for "
                                 "N = 32); this one is {} × {}",
                                 strip.width, strip.height);
        }
        return std::nullopt;
    }
    GradingLut lut;
    lut.size = n;
    lut.texels.resize(static_cast<std::size_t>(n) * static_cast<std::size_t>(n) *
                      static_cast<std::size_t>(n));
    std::size_t i = 0;
    for (int b = 0; b < n; ++b) {
        for (int g = 0; g < n; ++g) {
            for (int r = 0; r < n; ++r) lut.texels[i++] = strip.at(b * n + r, g);
        }
    }
    return lut;
}

} // namespace obskur::render
