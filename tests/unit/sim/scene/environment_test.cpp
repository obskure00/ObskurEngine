// The environment's sun and ambient (roadmap M5.3, ARCHITECTURE.md §9.7).

#include "sim/scene/environment.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <glm/geometric.hpp>

#include <cmath>

using obskur::scene::Environment;

namespace {

bool near(glm::vec3 a, glm::vec3 b, float eps = 1e-4f) {
    return glm::length(a - b) < eps;
}

} // namespace

TEST_CASE("environment: the sun rises in the east, stands south at noon and sets in the west") {
    Environment env;
    env.noonElevation = 60.0f;
    env.timeOfDay = 12.0f;
    const float c = std::cos(60.0f * 3.14159265f / 180.0f);
    const float s = std::sin(60.0f * 3.14159265f / 180.0f);
    CHECK(near(obskur::scene::sunDirection(env), {0.0f, c, s})); // south (+y), up
    env.timeOfDay = 6.0f;
    CHECK(near(obskur::scene::sunDirection(env), {1.0f, 0.0f, 0.0f}));
    env.timeOfDay = 18.0f;
    CHECK(near(obskur::scene::sunDirection(env), {-1.0f, 0.0f, 0.0f}));
    env.timeOfDay = 9.0f;
    const glm::vec3 morning = obskur::scene::sunDirection(env);
    CHECK(morning.x > 0.0f); // south-east
    CHECK(morning.y > 0.0f);
    CHECK(morning.z > 0.0f);
    CHECK(std::abs(glm::length(morning) - 1.0f) < 1e-5f);
    // Midnight: below the horizon, no sunlight.
    env.timeOfDay = 0.0f;
    CHECK(obskur::scene::sunDirection(env).z < 0.0f);
    CHECK(obskur::scene::sunLight(env) == glm::vec3(0.0f));
    env.timeOfDay = 25.0f; // wraps to 1:00
    CHECK(obskur::scene::sunLight(env) == glm::vec3(0.0f));
}

TEST_CASE("environment: colours are decoded from sRGB and scaled by their intensity") {
    Environment env;
    env.skyColor = {255, 255, 255};
    env.ambient = 0.5f;
    CHECK(near(obskur::scene::skyLight(env), glm::vec3(0.5f)));
    env.groundColor = {0, 0, 0};
    CHECK(obskur::scene::groundLight(env) == glm::vec3(0.0f));
    CHECK(std::abs(obskur::scene::srgbToLinear(128) - 0.2158605f) < 1e-6f);
    env.timeOfDay = 12.0f;
    env.sunColor = {255, 255, 255};
    env.sunIntensity = 2.0f;
    CHECK(near(obskur::scene::sunLight(env), glm::vec3(2.0f)));
    // A scene starts unlit: the frame is the art as drawn.
    obskur::scene::Scene scene;
    CHECK_FALSE(scene.environment().lit);
}
