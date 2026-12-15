// Grading LUT strips (roadmap M7.2): the identity strip and unpacking strips into 3D texels.

#include "render/grading.hpp"

#include <doctest/doctest.h>

using obskur::render::identityLutStrip;
using obskur::render::lutFromStrip;

TEST_CASE("the identity strip is 1024 × 32 and unpacks to colour = position") {
    const obskur::assets::Image strip = identityLutStrip();
    CHECK(strip.width == 1024);
    CHECK(strip.height == 32);
    // Tile b holds blue, column r red, row g (from the top) green.
    CHECK(strip.at(0, 0) == glm::u8vec4(0, 0, 0, 255));
    CHECK(strip.at(31, 0) == glm::u8vec4(255, 0, 0, 255));
    CHECK(strip.at(0, 31) == glm::u8vec4(0, 255, 0, 255));
    CHECK(strip.at(31 * 32, 0) == glm::u8vec4(0, 0, 255, 255));
    CHECK(strip.at(1023, 31) == glm::u8vec4(255, 255, 255, 255));
    const auto lut = lutFromStrip(strip);
    REQUIRE(lut.has_value());
    CHECK(lut->size == 32);
    REQUIRE(lut->texels.size() == 32u * 32u * 32u);
    // x fastest (red), then y (green), then z (blue).
    CHECK(lut->texels[1] == glm::u8vec4(8, 0, 0, 255));
    CHECK(lut->texels[32] == glm::u8vec4(0, 8, 0, 255));
    CHECK(lut->texels[32 * 32] == glm::u8vec4(0, 0, 8, 255));
    CHECK(lut->texels.back() == glm::u8vec4(255, 255, 255, 255));
}

TEST_CASE("strips of other sizes: N² × N for N from 2 to 64") {
    CHECK(lutFromStrip(identityLutStrip(16))->size == 16);
    CHECK(lutFromStrip(identityLutStrip(2))->texels.size() == 8u);
    std::string error;
    CHECK(!lutFromStrip(obskur::assets::Image(1024, 31), &error));
    CHECK(error == "a LUT strip is N² × N pixels for N from 2 to 64 (1024 × 32 for N = 32); this "
                   "one is 1024 × 31");
    CHECK(!lutFromStrip(obskur::assets::Image(1, 1), &error));
}
