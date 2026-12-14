#pragma once

#include <glm/vec2.hpp>

namespace obskur::det {

// Deterministic maths for values that feed back into the simulation (ARCHITECTURE.md §3
// invariant 5). The C library's sin, cos and atan2 are not required to be correctly rounded, and
// glibc, Apple's libm and the Microsoft CRT return different last bits. These use only +, −, ×, ÷,
// floor and sqrt, which IEEE 754 rounds exactly, so they give bit-identical results on every
// platform. Engine simulation code is compiled with -ffp-contract=off (no fused multiply-add) for
// the same reason (cmake/Warnings.cmake).
//
// Results are within 2 ulp of float of the true value for |x| ≤ 10^5 (unit tests check it).
// Larger arguments lose precision in the range reduction, which never happens for angles.

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kTwoPi = 6.28318530717958647692f;
inline constexpr float kHalfPi = 1.57079632679489661923f;

float sin(float x);
float cos(float x);
// Both at once, sharing the range reduction.
void sincos(float x, float& s, float& c);
// atan(y / x) in (−π, π], with atan2(0, 0) = 0 and the signs of the C function otherwise.
float atan2(float y, float x);
// Correctly rounded by IEEE 754, so deterministic; here for completeness.
float sqrt(float x);

// The unit vector at angle a (radians, counter-clockwise from +x).
glm::vec2 direction(float a);
// The angle of v, atan2(v.y, v.x).
float angle(glm::vec2 v);
// a wrapped into (−π, π].
float wrapAngle(float a);

} // namespace obskur::det
