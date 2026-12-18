#include "sim/anim/sprite_sheet.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <vector>

using namespace obskur::anim;
using obskur::assets::AssetManager;
using obskur::assets::Handle;

namespace {

const std::filesystem::path kFixtures =
    std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" / "fixtures" / "aseprite";

std::vector<int> seq(std::initializer_list<int> v) {
    return v;
}

// A minimal json-array sheet with the given tags and frame entries.
std::string sheetJson(const std::string& tags, const std::string& extraFrame = "") {
    return R"({ "frames": [
   { "frame": { "x": 0, "y": 0, "w": 4, "h": 4 }, "duration": 50 },
   { "frame": { "x": 4, "y": 0, "w": 4, "h": 4 }, "duration": 60 },
   { "frame": { "x": 8, "y": 0, "w": 4, "h": 4 }, "duration": 70 })" +
           extraFrame + R"( ],
 "meta": { "image": "s.png", "frameTags": [ )" +
           tags + R"( ] } })";
}

} // namespace

TEST_CASE("Aseprite import: the hero fixture's frames, clips, events, slices and layers") {
    AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(kFixtures));
    const Handle<SpriteSheet> hero = assets.loadNow<SpriteSheet>("hero.json");
    REQUIRE(hero.ready());
    const SpriteSheet& s = *hero;

    CHECK(s.image == "hero.png");
    CHECK(s.albedo.width == 18 * 16);
    CHECK(s.albedo.height == 24);
    REQUIRE(s.frames.size() == 18);
    CHECK(s.frames[5].pos == glm::ivec2(80, 0));
    CHECK(s.frames[5].size == glm::ivec2(16, 24));
    CHECK(s.frames[0].durationMs == 120);
    CHECK(s.frames[14].durationMs == 260);
    CHECK(s.frames[17].durationMs == 160);

    // The pivot slice: bounds (7, 22) + pivot (1, 1) = the devart foot texel on every frame.
    for (const Frame& f : s.frames) CHECK(f.pivot == glm::ivec2(8, 23));

    // hit:body changes at frame 15; attach:hand exists from frame 15 on, with its user data.
    REQUIRE(s.frames[0].slices.size() == 1);
    CHECK(s.frames[0].slices[0].name == "hit:body");
    CHECK(s.frames[0].slices[0].rect == glm::ivec4(4, 6, 8, 17));
    CHECK(s.frames[14].slices[0].rect == glm::ivec4(4, 6, 8, 17));
    REQUIRE(s.frames[15].slices.size() == 2);
    CHECK(s.frames[15].slices[0].rect == glm::ivec4(4, 6, 10, 17));
    CHECK(s.frames[16].slices[1].name == "attach:hand");
    CHECK(s.frames[16].slices[1].pivot == glm::ivec2(10, 12));
    CHECK(s.frames[16].slices[1].data == "weapon");

    REQUIRE(s.clips.size() == 5);
    const Clip& walkE = s.clips[static_cast<std::size_t>(s.findClip("walk_e"))];
    CHECK(walkE.base == "walk");
    CHECK(walkE.direction == Direction::E);
    CHECK(walkE.sequence == seq({4, 5, 6, 7}));
    CHECK(walkE.repeat == 0);
    REQUIRE(walkE.events.size() == 2);
    CHECK(walkE.events[0].frame == 1);
    CHECK(walkE.events[0].name == "footstep");

    const Clip& idle = s.clips[static_cast<std::size_t>(s.findClip("idle"))];
    CHECK_FALSE(idle.direction.has_value());
    CHECK(idle.play == PlayDirection::PingPong);
    CHECK(idle.sequence == seq({12, 13, 14, 13}));

    const Clip& attack = s.clips[static_cast<std::size_t>(s.findClip("attack_e"))];
    CHECK(attack.repeat == 1);
    REQUIRE(attack.events.size() == 2);
    CHECK(attack.events[0].name == "hitbox:on");
    CHECK(attack.events[1].frame == 2);

    // Material layers: @normal and @depth are present, @emissive is not.
    REQUIRE(s.normal.has_value());
    REQUIRE(s.depth.has_value());
    CHECK_FALSE(s.emissive.has_value());
    const auto material = s.material();
    REQUIRE(material.has_value());
    CHECK(material->at(0, 0) == glm::u8vec4(0, 0, 0, 128)); // transparent corner: neutral
    CHECK(material->at(7, 12).a == 130);                          // the chest bulges 2 px
    CHECK(material->at(7, 12).b == 230);
    CHECK(assets.files(hero.id()) ==
          std::vector<std::string>{"hero.json", "hero.events.json", "hero.png", "hero@normal.png",
                                   "hero@emissive.png", "hero@depth.png"});
}

TEST_CASE("Aseprite import: directional sets, mirror rules and fallbacks") {
    AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(kFixtures));
    const Handle<SpriteSheet> handle = assets.loadNow<SpriteSheet>("hero.json");
    const SpriteSheet& s = *handle;
    const int walkS = s.findClip("walk_s");
    const int walkE = s.findClip("walk_e");
    const int walkN = s.findClip("walk_n");

    CHECK(s.findClip("walk", Direction::S) == ClipRef{walkS, false});
    CHECK(s.findClip("walk", Direction::E) == ClipRef{walkE, false});
    CHECK(s.findClip("walk", Direction::W) == ClipRef{walkE, true}); // west = east flipped
    CHECK(s.findClip("walk", Direction::N) == ClipRef{walkN, false});
    CHECK(s.findClip("walk", Direction::NE) == ClipRef{walkE, false}); // diagonal: east part
    CHECK(s.findClip("walk", Direction::SW) == ClipRef{walkE, true});
    CHECK(s.findClip("attack", Direction::W) == ClipRef{s.findClip("attack_e"), true});
    CHECK(s.findClip("attack", Direction::S).clip == -1); // no south, north or plain attack
    CHECK(s.findClip("idle", Direction::NW) == ClipRef{s.findClip("idle"), false});
    CHECK(s.findClip("swim", Direction::S).clip == -1);

    // Mirror rules are per sheet: without them west has no clip, and south-west falls back to its
    // south part.
    SpriteSheet noMirror = s;
    noMirror.mirrors = {};
    CHECK(noMirror.findClip("walk", Direction::W).clip == -1);
    CHECK(noMirror.findClip("walk", Direction::SW) == ClipRef{walkS, false}); // south part

    CHECK(directionSuffix(Direction::NW) == "nw");
    CHECK(directionFromSuffix("se") == Direction::SE);
    CHECK_FALSE(directionFromSuffix("x").has_value());
    CHECK(mirrored(Direction::NE) == Direction::NW);
    CHECK(mirrored(Direction::S) == Direction::S);
}

TEST_CASE("Aseprite import: play directions, repeat counts, events and errors") {
    const auto ok =
        parseAseprite(sheetJson(R"({ "name": "a", "from": 0, "to": 2, "direction": "reverse" },
                     { "name": "b", "from": 0, "to": 2, "direction": "pingpong_reverse" },
                     { "name": "c", "from": 1, "to": 1, "direction": "pingpong", "repeat": "3" },
                     { "name": "d_q", "from": 0, "to": 0, "direction": "forward", "data": "0:x" })"),
                      "t.json", R"({ "d_q": "0:y:z" })");
    REQUIRE(ok.has_value());
    CHECK(ok->clips[0].sequence == seq({2, 1, 0}));
    CHECK(ok->clips[1].sequence == seq({2, 1, 0, 1}));
    CHECK(ok->clips[2].sequence == seq({1}));
    CHECK(ok->clips[2].repeat == 3);
    CHECK(ok->clips[3].base == "d_q"); // "q" is not a direction
    REQUIRE(ok->clips[3].events.size() == 2); // tag data, then the sidecar
    CHECK(ok->clips[3].events[1].name == "y:z");
    CHECK(ok->frames[0].pivot == glm::ivec2(2, 3)); // no pivot slice: bottom centre

    // json-hash frames are ordered by their frame number, not by key.
    const auto hash = parseAseprite(R"({ "frames": {
        "s 10.aseprite": { "frame": { "x": 2, "y": 0, "w": 1, "h": 1 } },
        "s 2.aseprite": { "frame": { "x": 1, "y": 0, "w": 1, "h": 1 } },
        "s 0.aseprite": { "frame": { "x": 0, "y": 0, "w": 1, "h": 1 } } },
        "meta": { "image": "s.png" } })",
                                    "h.json");
    REQUIRE(hash.has_value());
    CHECK(hash->frames[1].pos.x == 1);
    CHECK(hash->frames[2].pos.x == 2);

    CHECK_FALSE(parseAseprite("{", "bad.json").has_value());
    CHECK_FALSE(
        parseAseprite(R"({ "frames": [] , "meta": { "image": "s.png" } })", "e").has_value());
    CHECK_FALSE(parseAseprite(R"({ "frames": [ { "frame": {} } ], "meta": {} })", "e").has_value());
    CHECK_FALSE(
        parseAseprite(sheetJson(R"({ "name": "a", "from": 2, "to": 3 })"), "range").has_value());
    CHECK_FALSE(
        parseAseprite(sheetJson(R"({ "name": "a", "from": 0, "to": 1, "direction": "up" })"), "dir")
            .has_value());
    CHECK_FALSE(
        parseAseprite(sheetJson(R"({ "name": "a", "from": 0, "to": 1, "data": "footstep" })"), "ev")
            .has_value());
    CHECK_FALSE(
        parseAseprite(sheetJson(R"({ "name": "a", "from": 0, "to": 1, "data": "2:late" })"), "ev")
            .has_value());
    CHECK_FALSE(parseAseprite(sheetJson("", R"(, { "frame": { "x": 0, "y": 0, "w": 4, "h": 4 },
                                               "trimmed": true })"),
                              "trim")
                    .has_value());

    const auto events = parseFrameEvents(" 3:footstep\t7:footstep,2:hitbox:on ");
    REQUIRE(events.has_value());
    REQUIRE(events->size() == 3);
    CHECK((*events)[2].frame == 2);
    CHECK((*events)[2].name == "hitbox:on");
    CHECK(parseFrameEvents("")->empty());
    CHECK_FALSE(parseFrameEvents("x:footstep").has_value());
    CHECK_FALSE(parseFrameEvents("3:").has_value());
}

TEST_CASE("Aseprite import: a sheet whose PNG is missing fails to the placeholder") {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_tests" / "sheet_missing";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const std::string json = sheetJson("");
    obskur::assets::writeFile({reinterpret_cast<const std::uint8_t*>(json.data()), json.size()},
                              dir / "s.json");
    AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(dir));
    const Handle<SpriteSheet> s = assets.loadNow<SpriteSheet>("s.json");
    CHECK(s.failed());
    CHECK(s->frames.size() == 1);
    CHECK(s->albedo == obskur::assets::placeholderImage());
    CHECK(s->clips.empty());
}

TEST_CASE("Aseprite import rejects a frame whose far edge would overflow an int") {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_tests" / "sheet_overflow";
    std::filesystem::create_directories(dir);
    REQUIRE(obskur::assets::savePng(obskur::assets::Image(12, 4), dir / "s.png"));
    const auto json =
        sheetJson("", R"(,{"frame":{"x":2147483647,"y":0,"w":2,"h":2},"duration":50})");
    obskur::assets::writeFile({reinterpret_cast<const std::uint8_t*>(json.data()), json.size()},
                              dir / "s.json");
    AssetManager assets({.workers = 0});
    REQUIRE(assets.vfs().mount(dir));
    CHECK(assets.loadNow<SpriteSheet>("s.json").failed());
}
