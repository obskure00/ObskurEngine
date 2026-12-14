#include "core/det_math.hpp"
#include "core/rng.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <cstring>

namespace det = obskur::det;

namespace {

// The distance between a and b in units in the last place of float.
double ulpDistance(float a, double exact) {
    const float ref = static_cast<float>(exact);
    const double ulp = std::nextafter(std::fabs(ref), INFINITY) - std::fabs(ref);
    return std::fabs(static_cast<double>(a) - exact) / ulp;
}

struct Fnv {
    std::uint64_t hash = 0xcbf29ce484222325ULL;
    void add(float f) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &f, sizeof f);
        for (int i = 0; i < 4; ++i) {
            hash ^= (bits >> (8 * i)) & 0xffu;
            hash *= 0x100000001b3ULL;
        }
    }
};

} // namespace

TEST_CASE("det trig is accurate") {
    obskur::Rng rng(1234u);
    double worstSin = 0.0;
    double worstCos = 0.0;
    double worstAtan = 0.0;
    for (int i = 0; i < 20000; ++i) {
        const float x = rng.uniform(-1000.0f, 1000.0f);
        const double xd = static_cast<double>(x);
        // Absolute error near zeros, relative error elsewhere.
        const double es = std::sin(xd);
        const double ec = std::cos(xd);
        worstSin = std::fmax(worstSin, std::fabs(es) < 1e-3 ? std::fabs(det::sin(x) - es) / 1.2e-10
                                                            : ulpDistance(det::sin(x), es));
        worstCos = std::fmax(worstCos, std::fabs(ec) < 1e-3 ? std::fabs(det::cos(x) - ec) / 1.2e-10
                                                            : ulpDistance(det::cos(x), ec));
        const float y = rng.uniform(-100.0f, 100.0f);
        const float z = rng.uniform(-100.0f, 100.0f);
        const double ea = std::atan2(static_cast<double>(y), static_cast<double>(z));
        worstAtan = std::fmax(worstAtan, ulpDistance(det::atan2(y, z), ea));
    }
    CHECK(worstSin <= 2.0);
    CHECK(worstCos <= 2.0);
    CHECK(worstAtan <= 2.0);
}

TEST_CASE("det trig special values") {
    CHECK(det::sin(0.0f) == 0.0f);
    CHECK(det::cos(0.0f) == 1.0f);
    CHECK(det::sin(det::kHalfPi) == 1.0f);
    CHECK(std::fabs(det::cos(det::kHalfPi)) < 1e-7f);
    CHECK(det::sin(-det::kHalfPi) == -1.0f);
    CHECK(det::cos(det::kPi) == -1.0f);
    CHECK(det::atan2(0.0f, 1.0f) == 0.0f);
    CHECK(det::atan2(1.0f, 0.0f) == det::kHalfPi);
    CHECK(det::atan2(-1.0f, 0.0f) == -det::kHalfPi);
    CHECK(det::atan2(0.0f, -1.0f) == det::kPi);
    CHECK(det::atan2(1.0f, 1.0f) == static_cast<float>(0.78539816339744830962));
    CHECK(det::atan2(0.0f, 0.0f) == 0.0f);
    CHECK(det::atan2(-0.0f, -1.0f) == -det::kPi);
    CHECK(det::sqrt(9.0f) == 3.0f);
    CHECK(det::wrapAngle(det::kTwoPi + 0.5f) == doctest::Approx(0.5f).epsilon(1e-6));
    CHECK(det::wrapAngle(-det::kPi) == doctest::Approx(det::kPi));
    CHECK(det::wrapAngle(2.5f * det::kPi) == doctest::Approx(det::kHalfPi));
    const glm::vec2 d = det::direction(det::kHalfPi);
    CHECK(std::fabs(d.x) < 1e-7f);
    CHECK(d.y == 1.0f);
    CHECK(det::angle({-1.0f, 0.0f}) == det::kPi);
    float s = 0.0f;
    float c = 0.0f;
    det::sincos(1.0f, s, c);
    CHECK(s == det::sin(1.0f));
    CHECK(c == det::cos(1.0f));
}

TEST_CASE("det trig outputs are fixed on every platform") {
    // A hash of the exact bits of 4096 results. It must match on Windows, macOS and Linux with
    // every compiler; a mismatch means a platform's floating point changed the last bits.
    obskur::Rng rng(77u);
    Fnv fnv;
    for (int i = 0; i < 4096; ++i) {
        const float x = rng.uniform(-200.0f, 200.0f);
        const float y = rng.uniform(-50.0f, 50.0f);
        fnv.add(det::sin(x));
        fnv.add(det::cos(x));
        fnv.add(det::atan2(y, x));
        fnv.add(det::wrapAngle(x));
    }
    CHECK(fnv.hash == 2241134821978258590ULL);
}
