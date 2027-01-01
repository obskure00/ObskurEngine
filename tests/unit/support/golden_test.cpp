#include "support/golden.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>

using obskur::assets::Image;
using obskur::test::checkGolden;
using obskur::test::compareImages;
using obskur::test::GoldenConfig;

namespace {

constexpr glm::u8vec4 kBackground{28, 23, 41, 255};
constexpr glm::u8vec4 kRect{230, 168, 46, 255};

Image scene() {
    Image image(32, 16, kBackground);
    for (int y = 4; y < 10; ++y) {
        for (int x = 8; x < 20; ++x) image.set(x, y, kRect);
    }
    return image;
}

GoldenConfig tempConfig(const char* test) {
    const auto root = std::filesystem::temp_directory_path() / "obskur_tests" / "golden" / test;
    std::filesystem::remove_all(root);
    return {.goldenDir = root / "goldens", .outDir = root / "out", .update = false};
}

} // namespace

TEST_CASE("compareImages accepts identical images") {
    const auto diff = compareImages(scene(), scene(), 0);
    CHECK(diff.matches());
    CHECK(diff.maxDelta == 0);
}

TEST_CASE("compareImages applies the per-channel tolerance") {
    Image actual = scene();
    actual.set(0, 0, kBackground + glm::u8vec4(1, 0, 0, 0));

    CHECK(compareImages(actual, scene(), 1).matches());

    const auto exact = compareImages(actual, scene(), 0);
    CHECK_FALSE(exact.matches());
    CHECK(exact.differingPixels == 1);
    CHECK(exact.maxDelta == 1);
}

TEST_CASE("compareImages locates and marks the differing pixels") {
    Image actual = scene();
    actual.set(25, 3, {255, 255, 255, 255});
    actual.set(26, 12, {0, 0, 0, 255});

    const auto diff = compareImages(actual, scene(), 1);
    CHECK(diff.differingPixels == 2);
    CHECK(diff.firstPos == glm::ivec2(25, 3)); // reading order: row 3 comes before row 12
    CHECK(diff.firstActual == glm::u8vec4(255, 255, 255, 255));
    CHECK(diff.firstExpected == kBackground);
    CHECK(diff.maxDelta == 232);
    CHECK(diff.visual.at(25, 3) == glm::u8vec4(255, 0, 255, 255));
    CHECK(diff.visual.at(26, 12) == glm::u8vec4(255, 0, 255, 255));
    CHECK(diff.visual.at(0, 0) != glm::u8vec4(255, 0, 255, 255));
}

TEST_CASE("compareImages reports a size mismatch") {
    const auto diff = compareImages(Image(4, 4), Image(4, 5), 1);
    CHECK(diff.sizeMismatch);
    CHECK_FALSE(diff.matches());
}

TEST_CASE("checkGolden: update mode writes the golden, then the same image passes") {
    GoldenConfig config = tempConfig("update");
    config.update = true;
    REQUIRE(checkGolden("scene", scene(), 1, config).passed);
    CHECK(std::filesystem::exists(config.goldenDir / "scene.png"));

    config.update = false;
    const auto result = checkGolden("scene", scene(), 1, config);
    CHECK_MESSAGE(result.passed, result.message);
    CHECK_FALSE(std::filesystem::exists(config.outDir));
}

TEST_CASE("checkGolden: select one exact renderer reference tied to the canonical pixels") {
    GoldenConfig config = tempConfig("renderer");
    const Image canonical = scene();
    Image other = canonical;
    other.set(5, 6, {229, 168, 46, 255});
    const auto source = config.goldenDir / "scene.png";
    REQUIRE(obskur::assets::savePng(canonical, source));
    config.profile = "test-driver";
    const auto variant = obskur::test::profilePath(config, "scene", canonical);
    CHECK_FALSE(checkGolden("scene", other, 0, config).passed); // missing
    REQUIRE(obskur::assets::savePng(other, variant));
    CHECK(checkGolden("scene", other, 0, config).passed);
    CHECK_FALSE(checkGolden("scene", canonical, 0, config).passed);
    Image drift = other;
    drift.set(5, 6, {228, 168, 46, 255});
    CHECK_FALSE(checkGolden("scene", drift, 0, config).passed);
    config.profile = "unknown";
    CHECK_FALSE(checkGolden("scene", other, 0, config).passed);
    CHECK(checkGolden("scene", canonical, 0, config).passed);
    config.profile = "test-driver";
    REQUIRE(obskur::assets::savePng(drift, source)); // stale
    CHECK_FALSE(checkGolden("scene", other, 0, config).passed);
    REQUIRE(obskur::assets::savePng(canonical, source));
    REQUIRE(obskur::assets::savePng(Image(1, 1), variant));
    CHECK_FALSE(checkGolden("scene", Image(1, 1), 0, config).passed);
    config.update = true;
    CHECK_FALSE(checkGolden("scene", other, 0, config).passed);
    CHECK(obskur::assets::loadPng(source) == canonical);
}

TEST_CASE("checkGolden: a broken image fails with a readable message and diff images") {
    GoldenConfig config = tempConfig("broken");
    config.update = true;
    REQUIRE(checkGolden("scene", scene(), 1, config).passed);
    config.update = false;

    Image broken = scene();
    for (int y = 4; y < 10; ++y) broken.set(8, y, kBackground); // rectangle one pixel narrower

    const auto result = checkGolden("scene", broken, 1, config);
    CHECK_FALSE(result.passed);
    INFO(result.message);
    CHECK(result.message.find("6 of 512 pixels differ") != std::string::npos);
    CHECK(result.message.find("first at x=8 y=4") != std::string::npos);
    CHECK(result.message.find("got (28 23 41 255), want (230 168 46 255)") != std::string::npos);
    CHECK(result.message.find("OBSKUR_UPDATE_GOLDENS=1") != std::string::npos);
    CHECK(std::filesystem::exists(config.outDir / "scene.actual.png"));
    CHECK(std::filesystem::exists(config.outDir / "scene.expected.png"));
    CHECK(std::filesystem::exists(config.outDir / "scene.diff.png"));
}

TEST_CASE("checkGolden: a missing golden fails and says how to create it") {
    const GoldenConfig config = tempConfig("missing");
    const auto result = checkGolden("scene", scene(), 1, config);
    CHECK_FALSE(result.passed);
    CHECK(result.message.find("missing") != std::string::npos);
    CHECK(std::filesystem::exists(config.outDir / "scene.actual.png"));
}
