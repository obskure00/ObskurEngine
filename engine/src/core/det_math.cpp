#include "core/det_math.hpp"

#include <cmath>

namespace obskur::det {

namespace {

// π/2 split for Cody–Waite reduction: kPio2Hi has 33 significant bits, so k · kPio2Hi is exact
// for |k| < 2^20, and kPio2Lo carries the rest.
constexpr double kPio2Hi = 1.57079632673412561417e+00;
constexpr double kPio2Lo = 6.07710050650619224932e-11;
constexpr double kTwoOverPi = 6.36619772367581382433e-01;

// Taylor series of sin and cos on [−π/4, π/4] in double: the truncation error is below 1e-15,
// far below float's half ulp, so the final rounding to float decides the result.
double sinPoly(double r) {
    const double r2 = r * r;
    double p = -1.0 / 1307674368000.0;    // −1/15!
    p = p * r2 + 1.0 / 6227020800.0;      // 1/13!
    p = p * r2 - 1.0 / 39916800.0;        // −1/11!
    p = p * r2 + 1.0 / 362880.0;          // 1/9!
    p = p * r2 - 1.0 / 5040.0;            // −1/7!
    p = p * r2 + 1.0 / 120.0;             // 1/5!
    p = p * r2 - 1.0 / 6.0;               // −1/3!
    return r + r * r2 * p;
}

double cosPoly(double r) {
    const double r2 = r * r;
    double p = 1.0 / 20922789888000.0;    // 1/16!
    p = p * r2 - 1.0 / 87178291200.0;     // −1/14!
    p = p * r2 + 1.0 / 479001600.0;       // 1/12!
    p = p * r2 - 1.0 / 3628800.0;         // −1/10!
    p = p * r2 + 1.0 / 40320.0;           // 1/8!
    p = p * r2 - 1.0 / 720.0;             // −1/6!
    p = p * r2 + 1.0 / 24.0;              // 1/4!
    p = p * r2 - 0.5;                     // −1/2!
    return 1.0 + r2 * p;
}

// Reduces x to r ∈ [−π/4, π/4] with x = r + k·π/2, and returns k mod 4.
int reduce(double x, double& r) {
    const double k = std::floor(x * kTwoOverPi + 0.5);
    r = (x - k * kPio2Hi) - k * kPio2Lo;
    const auto q = static_cast<long long>(k);
    return static_cast<int>(q & 3);
}

// atan on [0, 1].
double atanUnit(double t) {
    // tan(π/8): above it, atan(t) = π/4 + atan((t − 1)/(t + 1)), which keeps |u| ≤ tan(π/8).
    constexpr double kTanPi8 = 0.41421356237309504880;
    constexpr double kPi4 = 0.78539816339744830962;
    double base = 0.0;
    double u = t;
    if (t > kTanPi8) {
        base = kPi4;
        u = (t - 1.0) / (t + 1.0);
    }
    // Taylor series u − u³/3 + u⁵/5 − …; at |u| ≤ 0.4143, 18 terms leave an error below 1e-16.
    const double u2 = u * u;
    double p = 0.0;
    for (int n = 35; n >= 3; n -= 2) {
        const double term = 1.0 / static_cast<double>(n);
        p = (((n - 1) / 2) % 2 == 0 ? term : -term) + u2 * p;
    }
    return base + (u + u * u2 * p);
}

} // namespace

void sincos(float x, float& s, float& c) {
    double r = 0.0;
    const int q = reduce(static_cast<double>(x), r);
    const double sr = sinPoly(r);
    const double cr = cosPoly(r);
    double sv = 0.0;
    double cv = 0.0;
    switch (q) {
    case 0:
        sv = sr;
        cv = cr;
        break;
    case 1:
        sv = cr;
        cv = -sr;
        break;
    case 2:
        sv = -sr;
        cv = -cr;
        break;
    default:
        sv = -cr;
        cv = sr;
        break;
    }
    s = static_cast<float>(sv);
    c = static_cast<float>(cv);
}

float sin(float x) {
    float s = 0.0f;
    float c = 0.0f;
    sincos(x, s, c);
    return s;
}

float cos(float x) {
    float s = 0.0f;
    float c = 0.0f;
    sincos(x, s, c);
    return c;
}

float atan2(float y, float x) {
    constexpr double kPiD = 3.14159265358979323846;
    constexpr double kPi2 = 1.57079632679489661923;
    const double ax = std::fabs(static_cast<double>(x));
    const double ay = std::fabs(static_cast<double>(y));
    if (ax == 0.0 && ay == 0.0) {
        // atan2(±0, +0) = ±0 and atan2(±0, −0) = ±π, like the C function.
        if (std::signbit(x)) return std::signbit(y) ? -kPi : kPi;
        return y;
    }
    double a = ay <= ax ? atanUnit(ay / ax) : kPi2 - atanUnit(ax / ay); // atan(ay/ax) in [0, π/2]
    if (std::signbit(x)) a = kPiD - a;
    if (std::signbit(y)) a = -a;
    return static_cast<float>(a);
}

float sqrt(float x) {
    return std::sqrt(x);
}

glm::vec2 direction(float a) {
    float s = 0.0f;
    float c = 0.0f;
    sincos(a, s, c);
    return {c, s};
}

float angle(glm::vec2 v) {
    return atan2(v.y, v.x);
}

float wrapAngle(float a) {
    constexpr double kTwoPiD = 6.28318530717958647692;
    const double d = static_cast<double>(a);
    double w = d - kTwoPiD * std::floor(d / kTwoPiD + 0.5); // [−π, π)
    if (w <= -3.14159265358979323846) w += kTwoPiD;
    return static_cast<float>(w);
}

} // namespace obskur::det
