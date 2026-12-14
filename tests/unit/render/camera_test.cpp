// Camera snapping (roadmap M1.5, ARCHITECTURE.md §4.7): pixel rounding, the smooth camera's
// floor, fraction and margin, the upscale shift, and the world-anchored dither origin.

#include "render/camera.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <ostream> // doctest prints the compared std::string_view through operator<< (MSVC needs it)

namespace {

using obskur::CameraMode;
using obskur::render::CameraView;
using obskur::render::kDitherPeriod;
using obskur::render::snapCamera;
using obskur::render::upscaleShift;
using obskur::render::upscaleShiftInteger;

constexpr glm::ivec2 kView{640, 360};

} // namespace

TEST_CASE("the pixel camera rounds to the nearest whole pixel, half up") {
    const auto origin = [](glm::vec2 cam) {
        return snapCamera(cam, kView, CameraMode::Pixel).origin;
    };
    CHECK(origin({0.0f, 0.0f}) == glm::ivec2(0, 0));
    CHECK(origin({10.49f, 3.2f}) == glm::ivec2(10, 3));
    CHECK(origin({10.5f, 3.5f}) == glm::ivec2(11, 4));
    CHECK(origin({10.75f, 3.99f}) == glm::ivec2(11, 4));
    // Negative positions round the same way (half up), not away from zero.
    CHECK(origin({-0.5f, -1.5f}) == glm::ivec2(0, -1));
    CHECK(origin({-0.51f, -1.49f}) == glm::ivec2(-1, -1));
    CHECK(origin({-3.7f, -100.2f}) == glm::ivec2(-4, -100));

    const CameraView v = snapCamera({37.4f, 12.6f}, kView, CameraMode::Pixel);
    CHECK(v.framebufferSize == kView);
    CHECK(v.margin == 0);
    CHECK(v.fraction == glm::vec2(0.0f, 0.0f));
    CHECK(v.worldToFramebuffer({37, 13}) == glm::ivec2(0, 0));
}

TEST_CASE("the smooth camera renders a margin at floor(cam) and keeps frac(cam)") {
    const CameraView v = snapCamera({37.25f, 12.75f}, kView, CameraMode::Smooth);
    CHECK(v.margin == 1);
    CHECK(v.framebufferSize == kView + 2);
    CHECK(v.origin == glm::ivec2(36, 11)); // floor(cam) − 1
    CHECK(v.fraction.x == doctest::Approx(0.25));
    CHECK(v.fraction.y == doctest::Approx(0.75));
    // World pixel floor(cam) sits just inside the margin.
    CHECK(v.worldToFramebuffer({37, 12}) == glm::ivec2(1, 1));

    // Negative positions: floor, with the fraction still in [0, 1).
    const CameraView n = snapCamera({-0.25f, -3.0f}, kView, CameraMode::Smooth);
    CHECK(n.origin == glm::ivec2(-2, -4));
    CHECK(n.fraction.x == doctest::Approx(0.75));
    CHECK(n.fraction.y == 0.0f);

    // A position just below an integer never yields a fraction of 1.
    const float almost = std::nextafter(5.0f, 0.0f);
    const CameraView a = snapCamera({almost, -almost}, kView, CameraMode::Smooth);
    CHECK(a.fraction.x < 1.0f);
    CHECK(a.fraction.y < 1.0f);
    CHECK(a.fraction.x >= 0.0f);
    CHECK(a.fraction.y >= 0.0f);
}

TEST_CASE("smooth and pixel cameras agree at whole positions") {
    for (const glm::vec2 cam : {glm::vec2(0, 0), glm::vec2(12, -7), glm::vec2(-300, 1000)}) {
        const CameraView p = snapCamera(cam, kView, CameraMode::Pixel);
        const CameraView s = snapCamera(cam, kView, CameraMode::Smooth);
        CHECK(s.origin + s.margin == p.origin);
        CHECK(s.fraction == glm::vec2(0.0f, 0.0f));
        CHECK(upscaleShift(p, {3.0f, 3.0f}) == glm::vec2(0.0f, 0.0f));
        // The smooth shift skips exactly the margin: the same view as the pixel camera.
        CHECK(upscaleShiftInteger(s, 3) == glm::ivec2(3, 3));
    }
}

TEST_CASE("the upscale shift moves the view by frac(cam) in window pixels") {
    // x moves right with the camera; y is measured upwards (GL), so it moves the other way.
    const CameraView v = snapCamera({10.5f, 20.25f}, kView, CameraMode::Smooth);
    const glm::vec2 shift = upscaleShift(v, {4.0f, 4.0f});
    CHECK(shift.x == doctest::Approx(4.0 * 1.5));
    CHECK(shift.y == doctest::Approx(4.0 * 0.75));
    CHECK(upscaleShiftInteger(v, 4) == glm::ivec2(6, 3));
    // Integer shifts step one window pixel at a time as the fraction grows.
    int previous = -1;
    for (int i = 0; i < 16; ++i) {
        const CameraView s =
            snapCamera({100.0f + static_cast<float>(i) / 16.0f, 0.0f}, kView, CameraMode::Smooth);
        const int x = upscaleShiftInteger(s, 4).x;
        CHECK(x >= 4);
        CHECK(x <= 8);
        CHECK(x >= previous);
        previous = x;
    }
    // Pixel mode never shifts.
    const CameraView p = snapCamera({10.5f, 20.25f}, kView, CameraMode::Pixel);
    CHECK(upscaleShiftInteger(p, 4) == glm::ivec2(0, 0));
}

TEST_CASE("the dither origin is anchored to the world grid") {
    // The pattern index of a fixed world pixel never changes as the camera moves: the dither
    // pattern does not crawl (§4.7).
    const glm::ivec2 world{123, -45};
    const auto index = [&](const CameraView& v) {
        const glm::ivec2 fb = v.worldToFramebuffer(world);
        const glm::ivec2 i = fb + v.ditherOrigin;
        return glm::ivec2(((i.x % kDitherPeriod) + kDitherPeriod) % kDitherPeriod,
                          ((i.y % kDitherPeriod) + kDitherPeriod) % kDitherPeriod);
    };
    const glm::ivec2 expected{123 % kDitherPeriod,
                              ((-45 % kDitherPeriod) + kDitherPeriod) % kDitherPeriod};
    for (const CameraMode mode : {CameraMode::Pixel, CameraMode::Smooth}) {
        for (float x = -20.0f; x < 20.0f; x += 0.37f) {
            const CameraView v = snapCamera({x, x * -1.7f}, kView, mode);
            CHECK(v.ditherOrigin.x >= 0);
            CHECK(v.ditherOrigin.x < kDitherPeriod);
            CHECK(v.ditherOrigin.y >= 0);
            CHECK(v.ditherOrigin.y < kDitherPeriod);
            CHECK(index(v) == expected);
        }
    }
}

TEST_CASE("camera mode names round-trip") {
    CHECK(obskur::render::cameraModeName(CameraMode::Pixel) == "pixel");
    CHECK(obskur::render::cameraModeName(CameraMode::Smooth) == "smooth");
    CHECK(obskur::render::parseCameraMode("pixel") == CameraMode::Pixel);
    CHECK(obskur::render::parseCameraMode("smooth") == CameraMode::Smooth);
    CHECK_FALSE(obskur::render::parseCameraMode("Smooth").has_value());
    CHECK_FALSE(obskur::render::parseCameraMode("").has_value());
}
