#include "sim/anim/composition.hpp"

#include <doctest/doctest.h>
#include <ostream>

using namespace obskur;
using anim::Direction;

TEST_CASE("outfit: facing controls order and mirrors both attachment points") {
    anim::Frame body{.size = {10, 10}, .slices = {{"attach:hand", {}, {7, 6}, {}}}};
    anim::Frame part{.size = {10, 10},
                     .slices = {{"attach:hand", {}, {2, 3}, " weapon  n=-127\tse=127 "}}};
    scene::SpriteLayer slot{.name = "weapon", .path = "blade.json", .order = 4};
    auto place = [&](Direction direction, std::uint8_t flip = 0) {
        return anim::placeLayer(body, part, slot, direction, flip);
    };
    CHECK(place(Direction::N).warning.empty());
    CHECK(place(Direction::N).order == -127);
    CHECK(place(Direction::SE).order == 127);
    CHECK(place(Direction::W).order == 4);
    CHECK(place(Direction::E).offset == glm::ivec2(5, 3));
    CHECK(place(Direction::E, 1).offset == glm::ivec2(-5, 3));
    CHECK(place(Direction::E, 2).offset == glm::ivec2(5, -3));
    CHECK(place(Direction::E, 3).offset == glm::ivec2(-5, -3));
    for (auto invalid :
         {"n=-128", "e=128", "q=2", "w=7 w=8", "se", "sw=1x", "e=", "n=9999999999999"}) {
        CAPTURE(invalid);
        part.slices.front().data = std::string("weapon ") + invalid;
        CHECK_FALSE(place(Direction::E).warning.empty());
    }
    part.slices.front().data = "head n=2";
    CHECK(place(Direction::N).offset == glm::ivec2(0));
    CHECK(place(Direction::N).order == 4);
    part.slices.front().data = "weapon";
    CHECK(place(Direction::N).offset == glm::ivec2(5, 3));
    SUBCASE("ambiguous") {
        part.slices.push_back(part.slices.front());
    }
    SUBCASE("layout") {
        part.pos.x++;
    }
    SUBCASE("hand outside body") {
        body.slices.front().pivot.y = 10;
    }
    SUBCASE("bad grip") {
        part.slices.front().pivot.x = -1;
    }
    SUBCASE("missing") {
        body.slices.clear();
    }
    CHECK_FALSE(place(Direction::E).warning.empty());
}

TEST_CASE(
    "outfit: invalid sheets warn with slot, file, frame and socket without hiding other parts") {
    assets::AssetManager assets;
    anim::SpriteSheet body;
    body.albedo = assets::Image(2, 2, {20, 40, 50, 255});
    body.frames.push_back({.size = {2, 2}, .pivot = {1, 1}, .slices = {}});
    anim::SpriteSheet bad = body;
    bad.frames.front().slices.push_back({"attach:hand", {}, {}, "weapon"});
    const auto weapon = assets.add<anim::SpriteSheet>("blade.json", std::move(bad));
    const auto hair = assets.add<assets::Image>("hair.png", assets::Image(2, 2, {10, 20, 30, 255}));
    const auto empty = assets.add<anim::SpriteSheet>("empty.json", {});
    scene::SpriteLayers layers;
    layers.set({.name = "weapon", .path = "blade.json", .image = weapon.id()});
    layers.set(
        {.name = "head", .path = "hair.png", .image = hair.id(), .tint = {128, 255, 255, 255}});
    layers.set({.name = "body", .path = "loading.png", .visible = false});
    scene::Sprite sprite;
    sprite.flip = 3;
    sprite.swap = 2;
    fx::PaletteTables palette;
    palette.setSwap(2, fx::PaletteSwap{{{{10, 20, 30}, {80, 60, 40}}}});
    auto preview = [&](int f = 0) {
        return anim::paperDoll(assets, body, f, Direction::W, sprite, layers, palette);
    };
    const auto doll = preview();
    REQUIRE(doll.warnings.size() == 1);
    for (auto text : {"weapon", "blade.json", "frame 0", "missing body", "attach:hand"})
        CHECK(doll.warnings.front().find(text) != std::string::npos);
    CHECK(doll.pivot == glm::ivec2(0));
    CHECK(doll.image.at(0, 0) == glm::u8vec4(40, 60, 40, 255));
    CHECK(doll.order.size() == 2);
    layers.set({.name = "back", .path = "empty.json", .image = empty.id()});
    layers.set({.name = "body", .path = "missing.png", .image = assets::kNoAsset});
    CHECK(preview().warnings.size() == 3);
    CHECK(preview(-1).order.empty());
    CHECK(preview(1).order.empty());
    body.frames.front().pos.x = 1;
    CHECK(preview().order.empty());
    body.albedo = assets::Image(513, 2);
    body.frames.front().pos.x = 0;
    body.frames.front().size.x = 513;
    CHECK(preview().order.empty());
}
