#include "sim/assets/image.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

using obskur::assets::Image;
using obskur::assets::loadPng;
using obskur::assets::savePng;

namespace {

std::filesystem::path tempPath(const char* name) {
    return std::filesystem::temp_directory_path() / "obskur_tests" / name;
}

Image gradient(int w, int h) {
    Image image(w, h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            image.set(x, y,
                      {static_cast<std::uint8_t>(x * 16), static_cast<std::uint8_t>(y * 32),
                       static_cast<std::uint8_t>(x ^ y), static_cast<std::uint8_t>(255 - x)});
        }
    }
    return image;
}

} // namespace

TEST_CASE("Image stores RGBA8 pixels row by row from the top") {
    Image image(3, 2, {1, 2, 3, 4});
    CHECK(image.pixels.size() == 3 * 2 * 4);
    CHECK(image.at(2, 1) == glm::u8vec4(1, 2, 3, 4));

    image.set(1, 1, {9, 8, 7, 6});
    CHECK(image.at(1, 1) == glm::u8vec4(9, 8, 7, 6));
    CHECK(image.pixels[(1 * 3 + 1) * 4] == 9); // row 1, column 1
}

TEST_CASE("PNG save and load round-trip every channel exactly") {
    const Image original = gradient(16, 8);
    const auto path = tempPath("roundtrip.png");
    REQUIRE(savePng(original, path));

    const auto loaded = loadPng(path);
    REQUIRE(loaded.has_value());
    CHECK(*loaded == original);
}

TEST_CASE("PNG encoding is deterministic") {
    const Image image = gradient(16, 8);
    const auto a = tempPath("det_a.png");
    const auto b = tempPath("det_b.png");
    REQUIRE(savePng(image, a));
    REQUIRE(savePng(image, b));

    const auto read = [](const std::filesystem::path& p) {
        std::ifstream f(p, std::ios::binary);
        return std::string{std::istreambuf_iterator<char>(f), {}};
    };
    CHECK(read(a) == read(b));
}

TEST_CASE("loadPng fails cleanly on missing and corrupt files") {
    CHECK_FALSE(loadPng(tempPath("does_not_exist.png")).has_value());

    const auto path = tempPath("corrupt.png");
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << "not a png";
    CHECK_FALSE(loadPng(path).has_value());
}

TEST_CASE("savePng rejects an empty image") {
    CHECK_FALSE(savePng(Image{}, tempPath("empty.png")));
}

TEST_CASE("loadPng rejects a directory instead of throwing on a thumbnail read") {
    const auto path = tempPath("directory-thumbnail.png");
    std::filesystem::create_directories(path);
    CHECK_FALSE(loadPng(path));
}
