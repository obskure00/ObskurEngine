#include "sim/anim/composition.hpp"
#include "sim/anim/saddle.hpp"
#include "sim/input/devices.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "sim/world/terrain_walls.hpp"

#include <doctest/doctest.h>
#include <filesystem>
#include <ostream>

namespace {
using namespace obskur;
using namespace obskur::anim;
struct Ride {
    assets::AssetManager assets{assets::AssetManagerDesc{.workers = 0}};
    assets::Handle<SpriteSheet> horse, knight;
    scene::Scene level;
    entt::registry& reg = level.registry();
    entt::entity actor;
    input::Devices keys;
    std::vector<std::string> events;
    void cue(const AnimationEvent& e) {
        if (e.entity == actor) events.push_back(e.name);
    }
    Ride() {
        REQUIRE(assets.vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "games/river"));
        horse = assets.loadNow<SpriteSheet>("sprites/rider.json");
        knight = assets.loadNow<SpriteSheet>("sprites/knight.json");
        REQUIRE(horse.ready());
        REQUIRE(knight.ready());
        level.setAssets(&assets);
        level.setMap(world::TileMap({.size = {16, 16}}));
        level.systems().add(scene::Phase::Gameplay, "control", scene::playerControl);
        level.events().sink<AnimationEvent>().connect<&Ride::cue>(*this);
        actor = level.spawn({128, 128, 0});
        reg.emplace<physics::Body>(actor, physics::Body{.radius = 5.f});
        reg.emplace<scene::PlayerControl>(actor).turnAnimator = true;
        reg.emplace<scene::Sprite>(actor);
        reg.emplace<Animator>(actor).sheet = horse.id();
        reg.get<Animator>(actor).direction = Direction::E;
        auto& s = reg.emplace<Saddle>(actor);
        s.rider = knight.id();
        s.action = "interact";
    }
    void run(int steps = 1) {
        while (steps-- > 0) {
            level.input().latch(keys);
            level.step(1.f / 60.f);
        }
    }
    void wall(float y, float z = 0.f) {
        world::WallSegment w{{108.f, y}, {148.f, y}, z, z + 32.f, false};
        level.physics().setStaticSegments(55, {&w, 1});
    }
};

TEST_CASE("saddle: stride markers and grip survive turning through mirrored poses") {
    Ride r;
    auto& a = r.reg.get<Animator>(r.actor);
    auto& s = r.reg.get<Saddle>(r.actor);
    r.run(30);
    CHECK(r.events.empty());
    r.keys.keyDown(7); // D
    r.run(5);
    CHECK(r.events.empty());
    s.toggle = true; // moving
    r.run();
    CHECK_FALSE(s.transitioning);
    REQUIRE(r.events.size() == 1);
    CHECK(r.events[0] == "stride_left");
    const auto& layers = r.reg.get<scene::SpriteLayers>(r.actor);
    REQUIRE(layers.find("saddle"));
    CHECK(layers.find("saddle")->image == r.knight.id());
    r.keys.keyUp(7);
    r.keys.keyDown(4); // A
    r.run(12);
    CHECK(a.flip);
    REQUIRE(r.events.size() == 2);
    CHECK(r.events[1] == "stride_right");
    r.keys.keyUp(4);
    r.run(30);
    CHECK(r.events.size() == 2);
    for (int d = 0; d < 8; ++d) {
        const auto dir = static_cast<Direction>(d);
        for (auto tag : {"ride", "mount", "dismount", "beside"}) {
            const auto ref = r.horse->findClip(tag, dir);
            REQUIRE(ref.clip >= 0);
            const auto& clip = r.horse->clips[static_cast<std::size_t>(ref.clip)];
            for (int frame : clip.sequence) {
                const auto i = static_cast<std::size_t>(frame);
                REQUIRE(i < r.knight->frames.size());
                const auto pose = placeLayer(r.horse->frames[i], r.knight->frames[i],
                                             *layers.find("saddle"), dir, ref.flip);
                CHECK(pose.warning.empty());
                CHECK(pose.socket == "attach:saddle");
                if (clip.base == "ride") CHECK(pose.offset == glm::ivec2(0, frame % 2));
                if (clip.base == "beside") CHECK(pose.offset == glm::ivec2(ref.flip ? 14 : -14, 9));
            }
        }
    }
}

TEST_CASE("saddle: step down with interact, hold the same foot and remount") {
    Ride r;
    auto& a = r.reg.get<Animator>(r.actor);
    auto& s = r.reg.get<Saddle>(r.actor);
    r.wall(136, 30); // overhead
    r.run();
    r.keys.keyDown(8); // E
    r.run();
    r.keys.keyUp(8);
    REQUIRE(s.transitioning);
    CHECK(a.clip == "dismount");
    r.keys.keyDown(7);
    r.keys.keyDown(44); // locked during transition
    s.toggle = true;
    r.run(20);
    CHECK_FALSE(s.transitioning);
    CHECK_FALSE(s.mounted);
    CHECK_FALSE(s.blocked);
    CHECK(a.clip == "beside");
    const auto& t = r.reg.get<scene::Transform>(r.actor);
    CHECK(t.x == 128);
    CHECK(t.y == 128);
    CHECK(t.z == 0);
    r.keys.keyUp(7);
    r.keys.keyUp(44);
    s.toggle = true;
    r.run();
    CHECK(a.clip == "mount");
    CHECK(a.position == 0);
    r.run(18);
    CHECK(s.mounted);
    CHECK_FALSE(s.transitioning);
    CHECK(a.clip == "ride");
    CHECK(r.events.empty());
}

TEST_CASE("saddle: dismount clearance is checked before and after the clip") {
    Ride r;
    auto& s = r.reg.get<Saddle>(r.actor);
    auto& a = r.reg.get<Animator>(r.actor);
    r.run();
    SUBCASE("wall at the release foot") {
        r.wall(137);
    }
    SUBCASE("obstacle during the clip") {
        s.toggle = true;
        r.run(9);
        REQUIRE(s.transitioning);
        r.wall(137);
    }
    SUBCASE("another actor") {
        auto npc = r.level.spawn({123, 138, 0});
        r.reg.emplace<physics::Body>(npc, physics::Body{.radius = 2, .dynamic = false});
    }
    SUBCASE("insufficient floor") {
        r.level.teleport(r.actor, {4, 128, 0});
    }
    SUBCASE("in the air") {
        r.level.teleport(r.actor, {128, 128, 32});
    }
    SUBCASE("bad saddle socket") {
        auto broken = *r.knight;
        for (auto& f : broken.frames) f.slices.clear();
        r.knight = r.assets.add<SpriteSheet>("bad.json", std::move(broken));
        s.rider = r.knight.id();
    }
    SUBCASE("looping return clip") {
        auto broken = *r.horse;
        for (auto& c : broken.clips)
            if (c.base == "mount") c.repeat = 0;
        r.horse = r.assets.add<SpriteSheet>("loop.json", std::move(broken));
        a.sheet = r.horse.id();
    }
    SUBCASE("missing transition") {
        auto broken = *r.horse;
        std::erase_if(broken.clips, [](const auto& clip) { return clip.base == "mount"; });
        r.horse = r.assets.add<SpriteSheet>("bad.json", std::move(broken));
        a.sheet = r.horse.id();
    }
    s.toggle = true;
    r.run(21);
    CHECK(s.blocked);
    CHECK(s.mounted);
    CHECK_FALSE(s.transitioning);
    CHECK(a.clip == "ride");
}

TEST_CASE("saddle: mirroring the landing moves it to the other side of a wall") {
    Ride r;
    r.wall(137);
    r.reg.get<Animator>(r.actor).direction = Direction::W;
    auto& s = r.reg.get<Saddle>(r.actor);
    s.toggle = true;
    r.run(20);
    CHECK_FALSE(s.blocked);
    CHECK_FALSE(s.mounted);
}
TEST_CASE("saddle: an owned mount requires a usable on-foot sheet before release") {
    Ride r;
    auto& mount = r.reg.emplace<PersonalMount>(r.actor);
    mount.id = "millrace";
    auto& s = r.reg.get<Saddle>(r.actor);
    auto& control = r.reg.get<scene::PlayerControl>(r.actor);
    control.strideClip = "run";
    r.run();
    for (auto foot : {assets::kNoAsset, r.horse.id()}) {
        mount.foot = foot;
        s.toggle = true;
        r.run();
        CHECK_FALSE(s.transitioning);
        CHECK(s.blocked);
        CHECK(s.mounted);
        CHECK_FALSE(onFoot(r.reg, r.actor));
    }
}
TEST_CASE("saddle: detach only the reserved rider layer") {
    Ride r;
    r.run();
    auto& layers = r.reg.get<scene::SpriteLayers>(r.actor);
    layers.set({.name = "back", .path = "cloak.json"});
    REQUIRE(layers.find("saddle"));
    r.reg.remove<Saddle>(r.actor);
    CHECK_FALSE(layers.find("saddle"));
    CHECK(layers.find("back"));
}
} // namespace
