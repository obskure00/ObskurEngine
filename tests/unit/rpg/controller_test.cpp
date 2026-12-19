// The RPG player controller (roadmap M12.3): jump buffering and coyote time, the interactable
// pick among several at different heights, Interacted, and status flags that stop it.

#include "rpg/actors/controller.hpp"
#include "rpg/stats/status.hpp"
#include "sim/input/devices.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include <memory>
#include <string>
#include <vector>

using namespace obskur;
using physics::Body;
using rpg::Interactable;
using rpg::PlayerController;
using scene::Transform;

namespace {

constexpr float kDt = 1.0f / 60.0f;
constexpr std::uint16_t kE = 8;      // key:E, interact
constexpr std::uint16_t kW = 26;     // key:W, screen up
constexpr std::uint16_t kSpace = 44; // key:Space, jump
constexpr std::uint16_t kLeftX = 0;  // pad:LeftX
constexpr std::uint16_t kLeftY = 1;  // pad:LeftY

struct Game {
    scene::Scene scene;
    input::Devices devices;
    entt::entity hero;

    explicit Game(const world::TileMap& map = world::TileMap({.size = {16, 16}}),
                  glm::vec3 at = {128.0f, 128.0f, 0.0f}) {
        rpg::registerActorTypes();
        scene.setMap(map);
        hero = scene.spawn(at);
        scene.registry().emplace<Body>(hero);
        scene.registry().emplace<PlayerController>(hero);
        rpg::addPlayerController(scene);
    }
    void run(int steps) {
        for (int i = 0; i < steps; ++i) {
            scene.input().latch(devices);
            scene.step(kDt);
        }
    }
    entt::entity prop(glm::vec3 at, Interactable it = {}) {
        const entt::entity e = scene.spawn(at);
        scene.registry().emplace<Interactable>(e, std::move(it));
        return e;
    }
    void stick(glm::vec2 screen) {
        devices.gamepadAxis(kLeftX, screen.x);
        devices.gamepadAxis(kLeftY, screen.y);
    }
    Transform& t() { return scene.registry().get<Transform>(hero); }
    Body& b() { return scene.registry().get<Body>(hero); }
    PlayerController& c() { return scene.registry().get<PlayerController>(hero); }
};

Interactable kind(std::string k, bool facing = true) {
    Interactable it;
    it.kind = std::move(k);
    it.facingRequired = facing;
    return it;
}

// A plateau one level (16 units) up north of y = 128, as in the M3 acceptance test.
world::TileMap plateau() {
    world::TileMap map({.size = {16, 16}});
    map.fillLevel({0, 0}, {16, 8}, 1);
    return map;
}

} // namespace

TEST_CASE("the interactable pick: range, height, facing, distance and enabled") {
    entt::registry reg;
    const auto put = [&](glm::vec3 at, Interactable it) {
        const entt::entity e = reg.create();
        reg.emplace<Transform>(e, Transform{.x = at.x, .y = at.y, .z = at.z});
        reg.emplace<Interactable>(e, std::move(it));
        return e;
    };
    const glm::vec2 south = rpg::facingDirection(scene::Facing::South); // world (1, 1)/√2
    CHECK(glm::length(south) == doctest::Approx(1.0f));
    const glm::vec3 feet{100.0f, 100.0f, 0.0f};
    const rpg::InteractQuery q{.position = feet, .height = 16.0f, .facing = south};
    const auto ahead = [&](float d) { return feet + glm::vec3(south * d, 0.0f); };

    // A sign ahead on the same floor.
    const entt::entity sign = put(ahead(12.0f), kind("sign"));
    CHECK(rpg::pickInteractable(reg, q) == sign);
    // A lever on the cliff above, nearer but 32 units up: out of reach.
    const entt::entity lever = put(ahead(6.0f) + glm::vec3(0, 0, 32.0f), kind("lever"));
    CHECK(rpg::pickInteractable(reg, q) == sign);
    // A chest on a table, 10 units up, nearer than the sign: within the tolerance.
    const entt::entity chest = put(ahead(8.0f) + glm::vec3(0, 0, 10.0f), kind("chest"));
    CHECK(rpg::pickInteractable(reg, q) == chest);
    // A switch in a pit below whose body reaches the floor: its top is within reach.
    const entt::entity pit = put(ahead(4.0f) - glm::vec3(0, 0, 20.0f), kind("pit"));
    CHECK(rpg::pickInteractable(reg, q) == chest);
    reg.emplace<Body>(pit, Body{.height = 16.0f});
    CHECK(rpg::pickInteractable(reg, q) == pit);
    reg.get<Interactable>(pit).enabled = false;
    CHECK(rpg::pickInteractable(reg, q) == chest);
    // Behind the actor: only when facing is not required.
    const entt::entity behind = put(feet - glm::vec3(south * 3.0f, 0.0f), kind("npc"));
    CHECK(rpg::pickInteractable(reg, q) == chest);
    reg.get<Interactable>(behind).facingRequired = false;
    // Behind counts more than ahead: 3 behind scores 9, the chest 8 ahead (+2.5 for height) 10.5.
    CHECK(rpg::pickInteractable(reg, q) == behind);
    reg.destroy(behind);
    // Out of range.
    reg.get<Interactable>(chest).range = 7.0f;
    CHECK(rpg::pickInteractable(reg, q) == sign);
    // Facing north instead: nothing in front.
    rpg::InteractQuery north = q;
    north.facing = rpg::facingDirection(scene::Facing::North);
    CHECK(rpg::pickInteractable(reg, north) == entt::entity{entt::null});
    // On the cliff, the lever is the one in reach.
    rpg::InteractQuery up = q;
    up.position.z = 32.0f;
    CHECK(rpg::pickInteractable(reg, up) == lever);
}

TEST_CASE("the controller walks, faces, and sends Interacted for its focus") {
    Game g;
    const entt::entity sign = g.prop({128.0f, 118.0f, 0.0f}, kind("sign"));
    // Facing south at the start: the sign (north of the hero) is behind.
    g.run(1);
    CHECK(g.c().focus == entt::entity{entt::null});
    g.devices.keyDown(kW); // screen up: facing north, towards the sign
    g.run(1);
    g.devices.keyUp(kW);
    CHECK(g.c().facing == scene::Facing::North);
    g.run(1);
    CHECK_FALSE(g.c().moving);
    CHECK(g.c().focus == sign);

    std::vector<std::string> used;
    struct Sink {
        std::vector<std::string>* out;
        void on(const rpg::Interacted& i) { out->push_back(i.kind); }
    } sink{&used};
    g.scene.events().sink<rpg::Interacted>().connect<&Sink::on>(sink);
    g.devices.keyDown(kE);
    g.run(1);
    g.run(1); // held: only the press counts
    g.devices.keyUp(kE);
    g.run(1);
    CHECK(used == std::vector<std::string>{"sign"});
}

TEST_CASE("coyote time: a jump just after walking off a ledge still takes off") {
    const glm::vec2 south = -glm::normalize(glm::vec2{1.0f, -0.5f}); // the stick for world +y
    const auto walkOff = [&](Game& g) {
        g.stick(south);
        for (int i = 0; i < 120 && g.b().onGround; ++i) g.run(1);
        REQUIRE_FALSE(g.b().onGround);
    };
    {
        Game g(plateau(), {128.0f, 110.0f, 16.0f});
        g.run(5);
        REQUIRE(g.t().z == 16.0f);
        walkOff(g);
        g.run(3); // 3 steps late: within 0.1 s
        g.devices.keyDown(kSpace);
        g.run(1);
        g.devices.keyUp(kSpace);
        CHECK(g.b().vz > 100.0f);
    }
    {
        Game g(plateau(), {128.0f, 110.0f, 16.0f});
        g.run(5);
        walkOff(g);
        g.run(9); // 0.15 s late
        g.devices.keyDown(kSpace);
        g.run(1);
        g.devices.keyUp(kSpace);
        CHECK(g.b().vz < 0.0f);
    }
}

TEST_CASE("jump buffering: a press shortly before landing jumps on landing") {
    // When does a jump from flat ground land? (Deterministic, so a second run can press just
    // before it.)
    int landing = 0;
    {
        Game g;
        g.devices.keyDown(kSpace);
        g.run(1);
        g.devices.keyUp(kSpace);
        while (!g.b().onGround && landing < 200) {
            g.run(1);
            ++landing;
        }
        REQUIRE(landing > 10);
    }
    const auto jumpAgain = [&](int early) {
        Game g;
        g.devices.keyDown(kSpace);
        g.run(1);
        g.devices.keyUp(kSpace);
        g.run(landing - early);
        g.devices.keyDown(kSpace); // in the air: buffered
        g.run(1);
        g.devices.keyUp(kSpace);
        bool again = false;
        for (int i = 0; i < early + 3 && !again; ++i) {
            g.run(1);
            again = g.b().vz > 100.0f;
        }
        return again;
    };
    CHECK(jumpAgain(4)); // 4 steps early: within 0.12 s
    CHECK_FALSE(jumpAgain(12)); // 0.2 s early: the buffer has run out
}

TEST_CASE("stunned stops the controller; rooted stops moving and jumping but not facing") {
    Game g;
    const entt::entity sign = g.prop({128.0f, 136.0f, 0.0f}, kind("sign")); // south, in front
    std::vector<rpg::StatDef> none;
    auto sheet = std::make_shared<const rpg::StatSheet>(*rpg::StatSheet::build(none));
    rpg::StatusEffectDef stun;
    stun.id = "stun";
    stun.duration = 1.0;
    stun.flags = "stunned";
    rpg::StatusEffectDef root = stun;
    root.id = "root";
    root.flags = "rooted";
    const std::vector<rpg::StatusEffectDef> defs{stun, root};
    auto lib = std::make_shared<const rpg::StatusLibrary>(*rpg::StatusLibrary::build(defs, *sheet));
    rpg::StatBlock block(sheet);
    auto& st =
        g.scene.registry().emplace<rpg::Statuses>(g.hero, rpg::Statuses{rpg::StatusEffects(lib)});
    g.run(1);
    CHECK(g.c().focus == sign);

    st.effects.apply(block, "stun");
    g.devices.keyDown(kW);
    g.devices.keyDown(kSpace);
    g.run(1);
    CHECK_FALSE(g.c().moving);
    CHECK(g.b().onGround);
    CHECK(g.c().focus == entt::entity{entt::null});
    CHECK(g.c().facing == scene::Facing::South);
    g.devices.keyUp(kSpace);
    st.effects.remove(block, "stun");

    st.effects.apply(block, "root");
    g.run(1);
    CHECK_FALSE(g.c().moving);
    CHECK(g.c().facing == scene::Facing::North); // turns in place
    CHECK(g.b().velocity == glm::vec2(0.0f));
    g.devices.keyUp(kW);
}

TEST_CASE("interaction: even a generous reach cannot select through the deck") {
    world::TileMap map({.size = {16, 16}, .floors = 2});
    map.fillLevel({0, 0}, map.size(), 3, 1);
    Game g(map, {128, 128, 0});
    auto it = kind("lever", false);
    it.heightTolerance = 100;
    const auto high = g.prop({129, 128, 48}, it);
    g.run(1);
    CHECK(g.c().focus == entt::entity{entt::null});
    const auto low = g.prop({142, 128, 0}, it);
    g.run(1);
    CHECK(g.c().focus == low);
    g.scene.teleport(g.hero, {141, 128, 48});
    g.run(2);
    CHECK(g.c().focus == high);
}
