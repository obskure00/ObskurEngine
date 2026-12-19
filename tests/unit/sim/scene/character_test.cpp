// The controllable character's pieces (roadmap M3.8): the player-control system, which turns
// the screen-space move axis into a world velocity and jump into a take-off, and the camera rig
// that follows an entity with a deadzone and lookahead.

#include "core/projection.hpp"
#include "sim/anim/animator.hpp"
#include "sim/input/devices.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/camera_rig.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include <cmath>
#include <filesystem>
#include <ostream>

using namespace obskur;
using physics::Body;
using scene::CameraRig;
using scene::Facing;
using scene::FollowDesc;
using scene::PlayerControl;
using scene::Scene;
using scene::Transform;

namespace {

constexpr float kDt = 1.0f / 60.0f;
constexpr std::uint16_t kD = 7;         // key:D, screen right
constexpr std::uint16_t kW = 26;        // key:W, screen up
constexpr std::uint16_t kSpace = 44;    // key:Space, jump
constexpr std::uint16_t kLeftX = 0;     // pad:LeftX
constexpr std::uint16_t kLeftY = 1;     // pad:LeftY

void checkVec(glm::vec2 a, glm::vec2 b) {
    CHECK(a.x == doctest::Approx(b.x).epsilon(1e-5));
    CHECK(a.y == doctest::Approx(b.y).epsilon(1e-5));
}

// A flat map with a hero that has PlayerControl and the player-control system.
struct Game {
    Scene scene;
    input::Devices devices;
    entt::entity hero;

    Game() {
        scene.setMap(world::TileMap({.size = {16, 16}}));
        hero = scene.spawn({128.0f, 128.0f, 0.0f});
        scene.registry().emplace<Body>(hero);
        scene.registry().emplace<PlayerControl>(hero);
        scene.systems().add(scene::Phase::Gameplay, "player control", scene::playerControl);
    }
    void run(int steps) {
        for (int i = 0; i < steps; ++i) {
            scene.input().latch(devices);
            scene.step(kDt);
        }
    }
    Transform& t() { return scene.registry().get<Transform>(hero); }
    Body& b() { return scene.registry().get<Body>(hero); }
    PlayerControl& c() { return scene.registry().get<PlayerControl>(hero); }
};

} // namespace

TEST_CASE("world directions map back to the screen directions that walk them") {
    checkVec(scene::worldToScreenDirection({0.0f, 0.0f}), {0.0f, 0.0f});
    // Along the map's axes and diagonals, including the pad's diagonals.
    for (const glm::vec2 w :
         {glm::vec2{1.0f, 0.0f}, glm::vec2{0.0f, -1.0f}, glm::vec2{1.0f, 1.0f},
          glm::vec2{-1.0f, 1.0f}, glm::vec2{0.3f, -0.9f}, glm::vec2{-2.0f, -0.5f}}) {
        const glm::vec2 s = scene::worldToScreenDirection(w);
        CHECK(glm::length(s) == doctest::Approx(1.0f));
        checkVec(scene::screenToWorldDirection(s), glm::normalize(w));
    }
}

TEST_CASE("screen directions map to world directions of the same screen heading") {
    const float r = 1.0f / std::sqrt(2.0f);
    checkVec(scene::screenToWorldDirection({1.0f, 0.0f}), {r, -r});  // right: east-north
    checkVec(scene::screenToWorldDirection({0.0f, 1.0f}), {r, r});   // down: south-east
    checkVec(scene::screenToWorldDirection({0.0f, -1.0f}), {-r, -r}); // up
    checkVec(scene::screenToWorldDirection({0.0f, 0.0f}), {0.0f, 0.0f});
    // The pad's diagonals walk along the map's axes.
    checkVec(scene::screenToWorldDirection(glm::normalize(glm::vec2{1.0f, 0.5f})), {1.0f, 0.0f});
    checkVec(scene::screenToWorldDirection(glm::normalize(glm::vec2{1.0f, -0.5f})), {0.0f, -1.0f});
    // Whatever the direction, the projected heading matches the screen one.
    for (const glm::vec2 s :
         {glm::vec2{0.3f, -0.9f}, glm::vec2{-1.0f, 0.2f}, glm::vec2{0.6f, 0.6f}}) {
        const glm::vec2 w = scene::screenToWorldDirection(s);
        const glm::vec2 p = project({w, 0.0f});
        checkVec(glm::normalize(p), glm::normalize(s));
    }
}

TEST_CASE("facing follows the closest screen direction") {
    CHECK(scene::facingFrom({1.0f, 0.2f}) == Facing::East);
    CHECK(scene::facingFrom({-1.0f, -0.2f}) == Facing::West);
    CHECK(scene::facingFrom({0.1f, -1.0f}) == Facing::North);
    CHECK(scene::facingFrom({0.1f, 1.0f}) == Facing::South);
    CHECK(scene::facingFrom({0.7f, 0.7f}) == Facing::South); // ties go to south
}

TEST_CASE("the move axis walks the hero along its screen direction at its speed") {
    Game g;
    g.devices.keyDown(kD); // screen right: world (1, −1)/√2
    g.run(60);
    const float r = 90.0f / std::sqrt(2.0f);
    checkVec(g.b().velocity, {r, -r});
    CHECK(g.t().x == doctest::Approx(128.0f + r).epsilon(0.01));
    CHECK(g.t().y == doctest::Approx(128.0f - r).epsilon(0.01));
    CHECK(g.c().facing == Facing::East);
    CHECK(g.c().moving);
    g.devices.keyUp(kD);
    g.run(1);
    checkVec(g.b().velocity, {0.0f, 0.0f});
    CHECK_FALSE(g.c().moving);
    CHECK(g.c().facing == Facing::East); // kept while standing

    // Half a stick walks at half speed.
    g.devices.gamepadAxis(kLeftX, 0.0f);
    g.devices.gamepadAxis(kLeftY, -0.6f); // 0.5 after the 0.2 dead zone
    g.run(1);
    CHECK(std::sqrt(glm::dot(g.b().velocity, g.b().velocity)) == doctest::Approx(45.0f));
    CHECK(g.c().facing == Facing::North);
}

TEST_CASE("jump takes off only from the ground") {
    Game g;
    g.devices.keyDown(kSpace);
    g.run(1);
    CHECK_FALSE(g.b().onGround);
    CHECK(g.t().z > 0.0f);
    g.devices.keyUp(kSpace);
    g.run(5);
    const float vz = g.b().vz;
    g.devices.keyDown(kSpace); // in the air: no double jump
    g.run(1);
    CHECK(g.b().vz < vz);
    g.devices.keyUp(kSpace);
    g.run(60);
    CHECK(g.b().onGround);
    CHECK(g.t().z == 0.0f);
    g.devices.keyDown(kW); // still walks after landing
    g.run(2);
    CHECK(g.c().moving);
}

TEST_CASE("the camera rig keeps the focus inside the deadzone") {
    CameraRig rig;
    const FollowDesc desc{.deadzone = {24.0f, 16.0f}, .lookahead = 0.0f, .offset = {0.0f, 0.0f}};
    rig.follow(entt::entity{1}, {100.0f, 50.0f}, desc);
    checkVec(rig.position(), {100.0f, 50.0f});
    checkVec(rig.previous(), {100.0f, 50.0f});
    rig.beginStep();
    rig.update({120.0f, 60.0f}, {0.0f, 0.0f}, kDt); // inside: the camera stays
    checkVec(rig.position(), {100.0f, 50.0f});
    rig.beginStep();
    rig.update({130.0f, 30.0f}, {0.0f, 0.0f}, kDt); // 6 right of it, 4 above it
    checkVec(rig.position(), {106.0f, 46.0f});
    checkVec(rig.interpolate(0.5f), {103.0f, 48.0f});
    rig.beginStep();
    rig.update({60.0f, 46.0f}, {0.0f, 0.0f}, kDt);
    checkVec(rig.position(), {84.0f, 46.0f});
    rig.jumpTo({0.0f, 0.0f});
    checkVec(rig.interpolate(0.5f), {0.0f, 0.0f});
}

TEST_CASE("the lookahead leads the direction of motion and holds it when stopping") {
    CameraRig rig;
    const FollowDesc desc{.deadzone = {0.0f, 0.0f},
                          .lookahead = 12.0f,
                          .lookaheadSpeed = 48.0f,
                          .offset = {0.0f, -12.0f}};
    rig.follow(entt::entity{1}, {0.0f, 0.0f}, desc);
    checkVec(rig.position(), {0.0f, -12.0f}); // the offset aims above the foot
    glm::vec2 target{0.0f, 0.0f};
    for (int i = 0; i < 60; ++i) { // 1 s moving right at 60 px/s
        target.x += 1.0f;
        rig.update(target, {60.0f, 0.0f}, kDt);
    }
    checkVec(rig.lookaheadOffset(), {12.0f, 0.0f}); // reached in 0.25 s
    checkVec(rig.position(), {72.0f, -12.0f});
    rig.update(target, {0.0f, 0.0f}, kDt);
    checkVec(rig.lookaheadOffset(), {12.0f, 0.0f});
    for (int i = 0; i < 15; ++i) rig.update(target, {-60.0f, 0.0f}, kDt);
    CHECK(rig.lookaheadOffset().x == doctest::Approx(0.0f).epsilon(1e-4)); // halfway round
}

TEST_CASE("the scene's camera follows its target, teleports with it and lets go when it dies") {
    Game g;
    g.scene.follow(g.hero, {.deadzone = {8.0f, 8.0f}, .lookahead = 0.0f});
    const glm::vec2 start = project({128.0f, 128.0f, 0.0f}) + glm::vec2{0.0f, -12.0f};
    checkVec(g.scene.camera().position(), start);
    REQUIRE(g.scene.camera().target() == g.hero);
    g.devices.keyDown(kD);
    g.run(60); // 90 px/s along screen right: the camera trails by the deadzone
    CHECK(g.scene.camera().position().x ==
          doctest::Approx(project({g.t().x, g.t().y, 0.0f}).x - 8.0f).epsilon(0.001));
    CHECK(g.scene.camera().position().y == doctest::Approx(start.y).epsilon(0.001));
    g.devices.keyUp(kD);
    g.scene.teleport(g.hero, {32.0f, 32.0f, 0.0f});
    checkVec(g.scene.camera().position(), project({32.0f, 32.0f, 0.0f}) + glm::vec2{0.0f, -12.0f});
    checkVec(g.scene.camera().previous(), g.scene.camera().position());
    g.scene.registry().destroy(g.hero);
    g.run(1);
    CHECK_FALSE(g.scene.camera().target());
}

TEST_CASE("M3 acceptance, headless: the character walks, jumps onto a ledge and falls off") {
    // The path demo_m3's autopilot takes, without a window, so every OS runs it: a plateau one
    // level up north of y = 128; the hero walks north into its cliff, jumps onto it, then walks
    // back south off the edge.
    Game g;
    world::TileMap map({.size = {16, 16}});
    map.fillLevel({0, 0}, {16, 8}, 1);
    g.scene.setMap(map);
    g.scene.teleport(g.hero, {128.0f, 200.0f, 0.0f});
    const glm::vec2 north = glm::normalize(glm::vec2{1.0f, -0.5f}); // the stick for world −y
    g.devices.gamepadAxis(kLeftX, north.x);
    g.devices.gamepadAxis(kLeftY, north.y);
    g.run(90);
    CHECK(g.t().y == doctest::Approx(132.0f).epsilon(0.01)); // stopped by the cliff
    CHECK(g.t().z == 0.0f);
    g.devices.keyDown(kSpace);
    g.run(1);
    g.devices.keyUp(kSpace);
    g.run(40);
    CHECK(g.b().onGround);
    CHECK(g.t().z == 16.0f); // on the ledge
    CHECK(g.t().y < 120.0f);
    g.devices.gamepadAxis(kLeftX, -north.x); // south
    g.devices.gamepadAxis(kLeftY, -north.y);
    bool fell = false;
    for (int i = 0; i < 90 && !fell; ++i) {
        g.run(1);
        fell = !g.b().onGround;
    }
    CHECK(fell);
    g.run(40);
    CHECK(g.b().onGround);
    CHECK(g.t().z == 0.0f); // fell off the cliff
    CHECK(g.t().y > 132.0f);
}

TEST_CASE(
    "player control: optional pose tracking keeps clip, idle orientation and gameplay facing") {
    Game g;
    using D = anim::Direction;
    auto& a = g.scene.registry().emplace<anim::Animator>(g.hero);
    a.direction = D::W;
    a.clip = "ride";
    g.devices.gamepadAxis(kLeftX, 1.f);
    g.run(1);
    CHECK(a.direction == D::W);
    CHECK(g.c().facing == Facing::East);
    g.c().turnAnimator = true;
    auto check = [&](float x, float y, D d) {
        g.devices.gamepadAxis(kLeftX, x);
        g.devices.gamepadAxis(kLeftY, y);
        g.run(1);
        CHECK(a.direction == d);
        CHECK(a.clip == "ride");
    };
    check(1, .4f, D::E);
    check(1, .43f, D::SE);
    check(.4f, 1, D::S);
    check(-1, 1, D::SW);
    check(-1, 0, D::W);
    check(-1, -1, D::NW);
    check(0, -1, D::N);
    check(1, -1, D::NE);
    CHECK(g.c().facing == Facing::North);
    check(0, 0, D::NE);
    CHECK_FALSE(g.c().moving);
    g.scene.registry().remove<anim::Animator>(g.hero);
    g.devices.keyDown(kD);
    g.run(1);
    CHECK(g.c().moving);
    CHECK_FALSE(g.scene.registry().all_of<anim::Animator>(g.hero));
}

TEST_CASE("player control: a named stride rests on frame zero without pausing later actions") {
    assets::AssetManager assets({.workers = 0});
    REQUIRE(
        assets.vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "art/actors/sedge/export"));
    const auto sheet = assets.loadNow<anim::SpriteSheet>("sedge.json");
    REQUIRE(sheet.ready());
    Game g;
    g.scene.setAssets(&assets);
    auto& sprite = g.scene.registry().emplace<scene::Sprite>(g.hero);
    auto& a = g.scene.registry().emplace<anim::Animator>(g.hero);
    a.sheet = sheet.id();
    a.play("run", anim::Direction::E);
    struct Steps {
        int count = 0;
        void cue(const anim::AnimationEvent&) { ++count; }
    } steps;
    g.scene.events().sink<anim::AnimationEvent>().connect<&Steps::cue>(steps);
    g.run(7);
    CHECK(steps.count == 1);
    CHECK(a.position == 1);
    g.c().strideClip = "run";
    g.c().turnAnimator = true;
    g.run(30);
    CHECK(steps.count == 1);
    CHECK(a.position == 0);
    CHECK(a.elapsedUs == 0);
    g.devices.keyDown(kW);
    g.run(32);
    CHECK(a.direction == anim::Direction::N);
    CHECK(a.position == 1);
    CHECK(a.cycles == 1);
    CHECK(steps.count == 4);
    g.devices.keyUp(kW);
    g.run(1);
    CHECK(a.position == 0);
    CHECK(a.cycles == 0);
    CHECK(a.elapsedUs == 0);
    CHECK(a.direction == anim::Direction::N);
    CHECK(sprite.srcPos == glm::ivec2(0, 74));
    g.run(120);
    CHECK(steps.count == 4);
    CHECK(sprite.srcPos == glm::ivec2(0, 74));
    g.devices.keyDown(kD);
    g.run(6);
    CHECK(steps.count == 5);
    CHECK(a.direction == anim::Direction::E);
    g.devices.keyUp(kD);
    g.run(1);
    a.play("attack");
    g.run(12);
    CHECK(a.position == 2);
    CHECK(steps.count == 6);
}
