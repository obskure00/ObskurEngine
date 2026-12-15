// Colour spaces (roadmap M7.1): the sRGB transfer functions and OKLab.

#include "core/color.hpp"

#include <doctest/doctest.h>

#include <cmath>

namespace {

bool near(glm::vec3 a, glm::vec3 b, float eps) {
    return std::abs(a.x - b.x) <= eps && std::abs(a.y - b.y) <= eps && std::abs(a.z - b.z) <= eps;
}

} // namespace

TEST_CASE("sRGB decode and encode are inverse at every 8-bit code") {
    using obskur::color::srgbDecode;
    using obskur::color::srgbEncode;
    for (int c = 0; c < 256; ++c) {
        const float v = float(c) / 255.0f;
        CHECK(std::lround(srgbEncode(srgbDecode(v)) * 255.0f) == c);
    }
    CHECK(srgbDecode(0.0f) == 0.0f);
    CHECK(srgbDecode(1.0f) == doctest::Approx(1.0f));
    CHECK(srgbDecode(0.5f) == doctest::Approx(0.214041f).epsilon(1e-5));
    CHECK(srgbEncode(2.0f) == doctest::Approx(1.0f)); // clamped
    CHECK(srgbEncode(-1.0f) == 0.0f);
}

TEST_CASE("OKLab matches the reference values") {
    using obskur::color::linearToOklab;
    // Values from Björn Ottosson's OKLab post (linear sRGB primaries and white).
    CHECK(near(linearToOklab({1.0f, 1.0f, 1.0f}), {1.0f, 0.0f, 0.0f}, 1e-4f));
    CHECK(near(linearToOklab({0.0f, 0.0f, 0.0f}), {0.0f, 0.0f, 0.0f}, 1e-6f));
    CHECK(near(linearToOklab({1.0f, 0.0f, 0.0f}), {0.62796f, 0.22486f, 0.12585f}, 1e-4f));
    CHECK(near(linearToOklab({0.0f, 1.0f, 0.0f}), {0.86644f, -0.23389f, 0.17950f}, 1e-4f));
    CHECK(near(linearToOklab({0.0f, 0.0f, 1.0f}), {0.45201f, -0.03246f, -0.31153f}, 1e-4f));
}

TEST_CASE("OKLab round-trips and grey has no chroma") {
    using obskur::color::linearToOklab;
    using obskur::color::oklabToLinear;
    for (int r = 0; r <= 8; ++r) {
        for (int g = 0; g <= 8; ++g) {
            for (int b = 0; b <= 8; ++b) {
                const glm::vec3 c = glm::vec3(r, g, b) / 8.0f;
                CHECK(near(oklabToLinear(linearToOklab(c)), c, 1e-4f));
            }
        }
        const glm::vec3 grey = linearToOklab(glm::vec3(float(r) / 8.0f));
        CHECK(std::abs(grey.y) < 1e-4f);
        CHECK(std::abs(grey.z) < 1e-4f);
    }
    // Lightness grows with brightness.
    CHECK(linearToOklab(glm::vec3(0.2f)).x < linearToOklab(glm::vec3(0.4f)).x);
}
