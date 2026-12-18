#include "sim/assets/image.hpp"
#include "tools/cook/aseprite_cook.hpp"
#include "tools/cook/material_preview.hpp"
#include <algorithm>
#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>

namespace {
namespace fs = std::filesystem;
using namespace obskur;
using assets::Image;

struct Sample {
    fs::path dir;
    explicit Sample(const char* test) : dir(fs::temp_directory_path() / "obskur_tests" / test) {
        fs::remove_all(dir);
        fs::create_directories(dir);
        std::ofstream(dir / "sample.json") << R"({"meta":{"image":"bar.png"},"frames":[
            {"frame":{"x":0,"y":0,"w":1,"h":1},"duration":100},
            {"frame":{"x":1,"y":0,"w":3,"h":1},"duration":100}]})";
        Image base(4, 1, {80, 80, 80, 255});
        base.set(0, 0, {255, 0, 0, 255});
        base.set(3, 0, {255, 255, 255, 127});
        save("", base);
    }
    void save(std::string suffix, const Image& map) const {
        REQUIRE(assets::savePng(map, dir / ("bar" + suffix + ".png")));
    }
    std::string run(std::string output = "result", std::size_t frame = 1) const {
        return cook::materialPreview(dir / "sample.json", frame, dir / output);
    }
    Image preview(const char* output) const {
        const auto error = run(output);
        REQUIRE_MESSAGE(error.empty(), error);
        auto result = assets::loadPng(dir / output / "turn.png");
        REQUIRE(result);
        return *result;
    }
};
} // namespace

TEST_CASE("material preview exports masks separately and preserves legacy input") {
    const auto runs = cook::asepriteRuns(
        "armor.ase", {"body", "@specular", "@roughness", "@occlusion", "@normal"});
    REQUIRE(runs.size() == 5);
    std::size_t i = 1;
    for (const std::string m : {"@normal", "@occlusion", "@roughness", "@specular"}) {
        auto it = std::find(runs[0].args.begin(), runs[0].args.end(), m);
        REQUIRE(it != runs[0].args.end());
        REQUIRE(it != runs[0].args.begin());
        CHECK(*(it - 1) == "--ignore-layer");
        CHECK(runs[i].output == "armor" + m + ".png");
        ++i;
    }
    const auto src = fs::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/aseprite/hero.json";
    const auto dir = fs::temp_directory_path() / "obskur_tests" / "preview_legacy";
    fs::remove_all(dir);
    REQUIRE(cook::materialPreview(src, 0, dir).empty());
    CHECK(fs::exists(dir / "index.html"));
    auto strip = assets::loadPng(dir / "turn.png");
    REQUIRE(strip);
    CHECK(strip->width == 16 * 16);
    CHECK(strip->height == 24);
    CHECK(fs::exists(dir / "1.png"));
    CHECK(fs::exists(dir / "3.png"));
    CHECK_FALSE(fs::exists(dir / "2.png"));
}

TEST_CASE("material preview crops the selected frame and applies per-texel defaults") {
    Sample sample("preview_defaults");
    const auto plain = sample.preview("plain");
    REQUIRE(plain.width == 48);
    CHECK(plain.at(0, 0).r == plain.at(0, 0).b);
    CHECK(plain.at(2, 0).a == 0);
    for (auto channel : cook::kMaterialLayers)
        sample.save(std::string(channel), Image(4, 1, {230, 30, 40, 127}));
    CHECK(sample.preview("clear") == plain);
    sample.save("@occlusion", Image(4, 1, {255, 0, 0, 255}));
    sample.save("@roughness", Image(4, 1, {255, 0, 0, 255}));
    sample.save("@specular", Image(4, 1, {0, 255, 255, 255}));
    sample.save("@depth", Image(4, 1, {130, 0, 0, 255}));
    CHECK(sample.preview("neutral") == plain);
    Image ao(4, 1, {255, 0, 0, 255});
    ao.set(1, 0, {0, 255, 255, 255});
    sample.save("@occlusion", ao);
    sample.save("@emissive", Image(4, 1, {0, 180, 0, 255}));
    auto lit = sample.preview("lit");
    CHECK(lit.at(0, 0).r < plain.at(0, 0).r);
    CHECK(lit.at(1, 0).r == plain.at(1, 0).r);
    CHECK(lit.at(0, 0).g > plain.at(0, 0).g);
    CHECK(lit.at(2, 0).a == 0);
    auto depth = assets::loadPng(sample.dir / "lit/3.png");
    REQUIRE(depth);
    CHECK(depth->at(0, 0).r == 130);
}

TEST_CASE("material preview rotates a narrower highlight across polished texels") {
    Sample sample("preview_polish");
    sample.save("@normal", Image(4, 1, {176, 128, 245, 255}));
    const auto matte = sample.preview("matte");
    CHECK(matte.at(0, 0).r > matte.at(24, 0).r);
    sample.save("@specular", Image(4, 1, {64, 0, 0, 255}));
    Image rough(4, 1, {255, 0, 0, 255});
    rough.set(1, 0, {0, 0, 0, 255});
    sample.save("@roughness", rough);
    const auto gloss = sample.preview("gloss");
    CHECK(gloss.at(0, 0).r > gloss.at(1, 0).r);
    CHECK(gloss.at(1, 0).r > matte.at(1, 0).r);
    CHECK(gloss.at(12, 0).r < gloss.at(13, 0).r);
    CHECK(gloss.at(24, 0).r == matte.at(24, 0).r);
}

TEST_CASE("material preview rejects bad frames and maps before writing") {
    Sample sample("preview_bad");
    CHECK_FALSE(sample.run("result", 2).empty());
    for (auto channel : cook::kMaterialLayers) {
        CAPTURE(channel);
        const std::string suffix(channel);
        sample.save(suffix, Image(2, 1));
        CHECK(sample.run("result", 0).find(suffix + " frame 1") != std::string::npos);
        sample.save(suffix, Image(5, 1));
        CHECK(sample.run().find(suffix + " frame 1") != std::string::npos);
        fs::remove(sample.dir / ("bar" + suffix + ".png"));
    }
    std::ofstream(sample.dir / "bar@depth.png") << "broken";
    CHECK_FALSE(sample.run().empty());
    fs::remove(sample.dir / "bar@depth.png");
    sample.save("", Image(1, 1));
    CHECK(sample.run().find("albedo frame 1") != std::string::npos);
    fs::remove(sample.dir / "bar.png");
    CHECK_FALSE(sample.run().empty());
    for (auto text :
         {"bad", R"({"frames":[],"meta":{"image":1}})",
          R"({"frames":[{"frame":{"x":0,"y":0,"w":1,"h":1}}],"meta":{"image":"../bad.png"}})"}) {
        std::ofstream(sample.dir / "sample.json") << text;
        CHECK_FALSE(sample.run().empty());
    }
    std::ofstream(sample.dir / "sample.json")
        << R"({"frames":[{"frame":{"x":0,"y":0,"w":1025,"h":1}}],"meta":{"image":"bar.png"}})";
    CHECK(sample.run("result", 0).find("exceeds") != std::string::npos);
    CHECK_FALSE(fs::exists(sample.dir / "result"));
}

TEST_CASE("material preview leaves existing output alone") {
    Sample sample("preview_destination");
    const auto before = sample.preview("result");
    CHECK_FALSE(sample.run().empty());
    CHECK(assets::loadPng(sample.dir / "result/turn.png") == before);
    CHECK_FALSE(sample.run("bar.png/subdir").empty());
}

TEST_CASE("material preview study shows distinct responses to the same moving light") {
    const auto src = fs::path(OBSKUR_SOURCE_DIR) / "art/materials/study.json";
    const auto dir = fs::temp_directory_path() / "obskur_tests" / "preview_study";
    fs::remove_all(dir);
    REQUIRE(cook::materialPreview(src, 0, dir).empty());
    const auto strip = assets::loadPng(dir / "turn.png");
    REQUIRE(strip);
    REQUIRE(strip->width == 16 * 144);
    REQUIRE(strip->height == 48);
    for (int i = 0; i < 7; ++i) CHECK(fs::exists(dir / (std::to_string(i) + ".png")));
    // Same location on each curved form, with the key light on the right and left.
    const auto response = [&](int x) {
        return int(strip->at(x, 24).g) - int(strip->at(8 * 144 + x, 24).g);
    };
    CHECK(response(128) > response(32));
    CHECK(response(32) > response(80));
    CHECK(strip->at(128, 24).g > 240);
}
