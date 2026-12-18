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

TEST_CASE("environment: the moon stands opposite the sun and takes over as the key light") {
    Environment env;
    env.timeOfDay = 0.0f; // midnight: the sun is below the horizon
    const glm::vec3 sun = obskur::scene::sunDirection(env);
    CHECK(sun.z < 0.0f);
    CHECK(obskur::scene::moonDirection(env) == -sun);
    // Without a moon, the key light is the (set) sun: no light.
    CHECK(obskur::scene::keyLightDirection(env) == sun);
    CHECK(obskur::scene::keyLight(env) == glm::vec3(0.0f));
    env.moonIntensity = 0.5f;
    CHECK(obskur::scene::keyLightDirection(env) == -sun);
    CHECK(obskur::scene::keyLight(env).b > 0.0f);
    CHECK(obskur::scene::keyLight(env) == obskur::scene::moonLight(env));
    // At noon the sun is the key light and the moon is down.
    env.timeOfDay = 12.0f;
    CHECK(obskur::scene::keyLightDirection(env) == obskur::scene::sunDirection(env));
    CHECK(obskur::scene::moonLight(env) == glm::vec3(0.0f));
    CHECK(obskur::scene::keyLight(env) == obskur::scene::sunLight(env));
}

TEST_CASE("environment: the day advances with dayMinutes and wraps at midnight") {
    Environment env;
    env.timeOfDay = 23.5f;
    obskur::scene::advanceDay(env, 10.0);
    CHECK(env.timeOfDay == 23.5f); // dayMinutes 0: the clock stands still
    env.dayMinutes = 24.0f; // one game hour per real minute
    obskur::scene::advanceDay(env, 60.0);
    CHECK(env.timeOfDay == doctest::Approx(0.5f));
    for (int i = 0; i < 60; ++i) obskur::scene::advanceDay(env, 1.0);
    CHECK(env.timeOfDay == doctest::Approx(1.5f).epsilon(1e-4));
}

TEST_CASE("environment: cycle keys are interpolated by the hour, wrapping at midnight") {
    using obskur::scene::TimeKey;
    Environment env;
    env.cycle = {TimeKey{.hour = 6.0f, .skyColor = {0, 0, 0}, .ambient = 0.2f, .gradeBlend = 1.0f},
                 TimeKey{.hour = 18.0f,
                         .skyColor = {255, 255, 255},
                         .ambient = 0.8f,
                         .sunIntensity = 0.0f,
                         .moonIntensity = 1.0f,
                         .gradeBlend = 0.0f}};
    env.timeOfDay = 6.0f;
    obskur::scene::applyCycle(env);
    CHECK(env.ambient == doctest::Approx(0.2f));
    CHECK(env.skyColor == glm::u8vec3(0, 0, 0));
    CHECK(env.gradeBlend == doctest::Approx(1.0f));
    env.timeOfDay = 12.0f; // halfway from 6 to 18
    obskur::scene::applyCycle(env);
    CHECK(env.ambient == doctest::Approx(0.5f));
    CHECK(env.sunIntensity == doctest::Approx(0.5f));
    CHECK(env.gradeBlend == doctest::Approx(0.5f));
    // Colours mix in linear light: halfway between black and white is code 188, not 128.
    CHECK(env.skyColor == glm::u8vec3(188, 188, 188));
    env.timeOfDay = 0.0f; // halfway from 18 back to 6, across midnight
    obskur::scene::applyCycle(env);
    CHECK(env.ambient == doctest::Approx(0.5f));
    CHECK(env.moonIntensity == doctest::Approx(0.5f));
    env.timeOfDay = 20.0f;
    obskur::scene::applyCycle(env);
    CHECK(env.ambient == doctest::Approx(0.8f - 0.6f / 6.0f));
    // One key holds all day.
    env.cycle.resize(1);
    env.timeOfDay = 15.0f;
    obskur::scene::applyCycle(env);
    CHECK(env.ambient == doctest::Approx(0.2f));
}

TEST_CASE("environment: presets round-trip through JSON") {
    using obskur::scene::environmentFromJson;
    using obskur::scene::environmentToJson;
    Environment env;
    env.lit = true;
    env.timeOfDay = 19.25f;
    env.skyColor = {1, 2, 3};
    env.lightBands = 5;
    env.gradeLut = "luts/day.png";
    env.gradeLutB = "luts/night.png";
    env.gradeBlend = 0.25f;
    env.vignetteStrength = 0.5f;
    env.vignetteColor = {10, 20, 30};
    env.moonIntensity = 0.4f;
    env.dayMinutes = 12.0f;
    env.windX = -3.5f;
    env.fogDensity = 0.125f;
    env.fogColor = {40, 50, 60};
    env.fogBands = 3;
    env.cloudCover = 0.4f;
    env.cloudSpeed = 1.5f;
    env.rain = 0.75f;
    env.leaves = 0.25f;
    env.leafColor = {180, 90, 30};
    env.wetness = 0.5f;
    env.cycle = {obskur::scene::TimeKey{.hour = 6.0f, .skyColor = {200, 100, 50}},
                 obskur::scene::TimeKey{.hour = 21.0f, .moonIntensity = 0.3f}};
    const std::string json = environmentToJson(env);
    std::string error;
    const auto back = environmentFromJson(json, &error);
    REQUIRE_MESSAGE(back.has_value(), error);
    CHECK(*back == env);
    CHECK(json.find("\"skyColor\": \"#010203\"") != std::string::npos);
    CHECK(*environmentFromJson(environmentToJson(Environment{})) == Environment{});
}

TEST_CASE("environment: a preset names only what it changes; bad presets are refused") {
    using obskur::scene::environmentFromJson;
    Environment base;
    base.lit = true;
    base.lightBands = 6;
    std::string error;
    const auto dusk =
        environmentFromJson(R"({"timeOfDay": 18.5, "sunColor": "#ff8040"})", &error, &base);
    REQUIRE_MESSAGE(dusk.has_value(), error);
    CHECK(dusk->lit);
    CHECK(dusk->lightBands == 6);
    CHECK(dusk->timeOfDay == 18.5f);
    CHECK(dusk->sunColor == glm::u8vec3(255, 128, 64));
    CHECK(!environmentFromJson(R"({"sunColour": "#ff8040"})", &error));
    CHECK(error == "environment: unknown key \"sunColour\"");
    CHECK(!environmentFromJson(R"({"sunColor": "ff8040"})", &error));
    CHECK(error == "environment: bad value for \"sunColor\"");
    CHECK(!environmentFromJson(R"({"sunColor": "#ff80zz"})", &error));
    CHECK(!environmentFromJson(R"({"sunColor": "#-f8040"})", &error));
    CHECK(environmentFromJson(R"({"sunColor": "#FF8040"})", &error)->sunColor ==
          glm::u8vec3(255, 128, 64));
    CHECK(!environmentFromJson(R"({"lightBands": 2.5})", &error));
    CHECK(!environmentFromJson(R"({"cycle": [{"hour": 6, "fog": 1}]})", &error));
    CHECK(error == "cycle[0]: unknown key \"fog\"");
    CHECK(!environmentFromJson("{", &error));
    CHECK(error == "not valid JSON");
}

TEST_CASE("environment: fog is lit by the sky and the key light, and dims at night") {
    Environment env;
    env.lit = true;
    env.fogColor = {255, 255, 255};
    env.timeOfDay = 12.0f;
    const glm::vec3 noon = obskur::scene::fogLight(env);
    CHECK(noon.r == doctest::Approx(1.0f)); // the sun and sky saturate it
    env.timeOfDay = 0.0f;
    env.moonIntensity = 0.0f;
    const glm::vec3 night = obskur::scene::fogLight(env);
    CHECK(night.r < noon.r);
    CHECK(night.r > 0.0f); // the sky still lights it
    env.moonIntensity = 1.0f;
    CHECK(obskur::scene::fogLight(env).r > night.r);
}

TEST_CASE("environment: the wind's offset grows with time and wraps to the noise period") {
    Environment env;
    env.windX = 6.0f;
    env.windY = -2.0f;
    using obskur::scene::windOffset;
    CHECK(near(glm::vec3(windOffset(env, 10.0, 1.0f, 0.0f), 0.0f), {60.0f, -20.0f, 0.0f}));
    CHECK(near(glm::vec3(windOffset(env, 10.0, 2.0f, 0.0f), 0.0f), {120.0f, -40.0f, 0.0f}));
    // Wrapped to [0, period): −20 becomes 236 in a period of 256.
    CHECK(near(glm::vec3(windOffset(env, 10.0, 1.0f, 256.0f), 0.0f), {60.0f, 236.0f, 0.0f}));
    // Hours later the offset stays within one period.
    const glm::vec2 late = windOffset(env, 36000.5, 1.0f, 256.0f);
    CHECK(late.x >= 0.0f);
    CHECK(late.x < 256.0f);
    CHECK(late.x == doctest::Approx(195.0f).epsilon(1e-3)); // 216003 mod 256
}

TEST_CASE("environment: a static preset over a cycling one drops the cycle that would undo it") {
    using obskur::scene::environmentFromJson;
    Environment base;
    base.cycle = {obskur::scene::TimeKey{.hour = 6.0f}, obskur::scene::TimeKey{.hour = 18.0f}};
    // Fog only: the cycle stays.
    CHECK(environmentFromJson(R"({"fogDensity": 0.1})", nullptr, &base)->cycle.size() == 2);
    // A cave's own sky: the cycle goes, so the sky stays as set.
    const auto cave = environmentFromJson(R"({"skyColor": "#101018"})", nullptr, &base);
    REQUIRE(cave.has_value());
    CHECK(cave->cycle.empty());
    CHECK(cave->skyColor == glm::u8vec3(16, 16, 24));
    // Its own cycle replaces the base's.
    CHECK(environmentFromJson(R"({"skyColor": "#101018", "cycle": [{"hour": 3}]})", nullptr, &base)
              ->cycle.size() == 1);
}

TEST_CASE("atmosphere: limits persist and blend independently across zones") {
    using namespace obskur::scene;
    auto low = environmentFromJson(R"({"bloomCap":0,"shaftCap":0,"fogCap":0,
        "exposure":-8,"gradeStrength":0,"bloomSpread":0})");
    auto high = environmentFromJson(R"({"bloomCap":64,"shaftCap":32,"fogCap":1,
        "exposure":8,"gradeStrength":0.5,"bloomSpread":0.25})");
    REQUIRE(low);
    REQUIRE(high);
    const auto mid = blendEnvironment(*low, *high, 0.25f);
    CHECK(mid.bloomCap == 16);
    CHECK(mid.shaftCap == 8);
    CHECK(mid.fogCap == 0.25f);
    CHECK(mid.exposure == -4);
    CHECK(mid.gradeStrength == 0.125f);
    CHECK(mid.bloomSpread == 0.0625f);
    CHECK(environmentFromJson(environmentToJson(mid)) == mid);
    auto patch = environmentFromJson(R"({"exposure":1})", nullptr, &mid);
    REQUIRE(patch);
    CHECK(patch->exposure == 1);
    patch->exposure = mid.exposure;
    CHECK(*patch == mid);
}

TEST_CASE("atmosphere: reject out-of-range and nonnumeric settings by name") {
    for (const std::string field :
         {"exposure", "bloomCap", "shaftCap", "fogCap", "gradeStrength", "bloomSpread"}) {
        const std::string upper = field == "exposure"                          ? "8.1"
                                  : field == "bloomCap" || field == "shaftCap" ? "64.1"
                                                                               : "1.01";
        for (auto value : {upper.c_str(), field == "exposure" ? "-9" : "-0.1", "false", "1e90"}) {
            CAPTURE(field);
            CAPTURE(value);
            std::string error;
            CHECK_FALSE(
                obskur::scene::environmentFromJson("{\"" + field + "\":" + value + "}", &error));
            CHECK(error.find(field) != std::string::npos);
        }
    }
}
