#include "core/local_file.hpp"
#include "rpg/combat/effects.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>

namespace {
using namespace obskur::rpg;
namespace fs = std::filesystem;

TEST_CASE("effect presets: save, reload and reject broken or blocked replacements") {
    const auto root = fs::temp_directory_path() / "obskur_tests" / "impact_preset";
    fs::remove_all(root);
    const auto path = root / "hammer.json";
    CHECK_FALSE(loadEffect(path));
    EffectPreset p;
    p.attachment = "attach:hand";
    p.direction = 6;
    p.rgb = 0x30a6fd;
    p.ticks = 60;
    p.reach = 12;
    p.count = 18;
    p.cap = 2;
    REQUIRE(saveEffect(path, p));
    REQUIRE(loadEffect(path) == p);
    const auto saved = obskur::readLocalText(path);
    REQUIRE(saved);
    fs::create_directory(root / "hammer.json.tmp");
    auto invalid = p;
    invalid.kind = EffectKind::Casting;
    CHECK_FALSE(saveEffect(path, invalid));
    CHECK(loadEffect(path) == p);
    fs::remove(root / "hammer.json.tmp");
    invalid.cap = 9;
    CHECK_FALSE(saveEffect(path, invalid));
    CHECK(loadEffect(path) == p);
    for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{
             {"impact", "other"},
             {"\"version\": 1", "\"version\": 2"},
             {"\"ticks\": 60", "\"ticks\": -1"},
             {"\"ticks\": 60", "\"ticks\": 6.5"},
             {"\"ticks\": 60", "\"ticks\": 4294967356"},
             {"\"count\": 18", "\"count\": 33"},
             {"\"cap\": 2", "\"cap\": 0"},
             {"\"cap\": 2", "\"other\": 2"},
             {"\"attach:hand\"", "true"},
             {"attach:hand", "hand"},
             {"{", "{\"extra\": true,"}}) {
        CAPTURE(to);
        auto text = *saved;
        const auto pos = text.find(from);
        REQUIRE(pos != std::string::npos);
        text.replace(pos, from.size(), to);
        std::ofstream(path) << text;
        CHECK_FALSE(loadEffect(path));
    }
    std::ofstream(path) << "{";
    CHECK_FALSE(loadEffect(path));
    CHECK_FALSE(loadEffect(root));
}

TEST_CASE("effect sequences: scrubbing reproduces a cast and releases its emitters") {
    for (auto kind : {EffectKind::Trail, EffectKind::Impact, EffectKind::Casting, EffectKind::Decal,
                      EffectKind::Death}) {
        CAPTURE(int(kind));
        EffectSequence seq;
        EffectPreset p;
        p.kind = kind;
        p.cap = 2;
        p.count = 32;
        REQUIRE(seq.configure(p));
        CHECK(seq.cursor() == 0);
        REQUIRE(seq.cast());
        seq.advance(9);
        REQUIRE(seq.pixels().size() == 32);
        std::vector<EffectPixel> frame(seq.pixels().begin(), seq.pixels().end());
        REQUIRE(seq.cast());
        for (int i = 0; i < 100; ++i) CHECK_FALSE(seq.cast());
        CHECK(seq.emitters() == 2);
        CHECK(seq.pixels().size() == 64);
        seq.advance(15);
        CHECK(seq.emitters() == 1);
        CHECK(seq.cursor() == 15);
        seq.advance(9);
        CHECK(seq.emitters() == 0);
        CHECK(seq.pixels().empty());
        seq.seek(9);
        CHECK(seq.emitters() == 0);
        CHECK(std::ranges::equal(seq.pixels(), frame));
        REQUIRE(seq.cast());
        seq.advance(9);
        seq.pause();
        CHECK(seq.emitters() == 0);
        seq.advance(100);
        CHECK(std::ranges::equal(seq.pixels(), frame));
        seq.seek(-1);
        CHECK(seq.cursor() == 0);
        REQUIRE(seq.cast());
        seq.skip();
        CHECK(seq.emitters() == 0);
        CHECK(seq.pixels().empty());
        REQUIRE(seq.cast());
        seq.advance(std::numeric_limits<int>::max());
        CHECK(seq.emitters() == 0);
        CHECK(seq.pixels().empty());
        seq.seek(p.ticks);
        CHECK(seq.pixels().empty());
    }
}

TEST_CASE("impact rotation and invalid edits keep the existing preset intact") {
    EffectSequence seq;
    EffectPreset p;
    REQUIRE(seq.configure(p));
    seq.seek(8);
    const auto east = seq.pixels().front().offset;
    CHECK(east.x > 0);
    p.direction = 4;
    REQUIRE(seq.configure(p));
    seq.seek(8);
    CHECK(seq.pixels().front().offset.x == doctest::Approx(-east.x));
    CHECK(seq.pixels().front().offset.y == doctest::Approx(-east.y).epsilon(0.0001));
    REQUIRE(seq.cast());
    for (auto key : {&EffectPreset::ticks, &EffectPreset::reach, &EffectPreset::count,
                     &EffectPreset::cap, &EffectPreset::rgb, &EffectPreset::direction}) {
        auto invalid = p;
        invalid.*key = -1;
        CHECK_FALSE(seq.configure(invalid));
        invalid.*key = std::numeric_limits<int>::max();
        CHECK_FALSE(seq.configure(invalid));
    }
    EffectPreset invalid = p;
    invalid.kind = static_cast<EffectKind>(99);
    CHECK_FALSE(seq.configure(invalid));
    CHECK(seq.preset() == p);
    CHECK(seq.emitters() == 1);
    p.cap = 1;
    CHECK(seq.configure(p));
    CHECK(seq.emitters() == 0);
}
} // namespace
