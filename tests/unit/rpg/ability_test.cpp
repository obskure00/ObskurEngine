// Abilities and projectiles (roadmap M12.8): costs and cooldowns, phases timed by records or by
// a clip's frame events, the dodge roll, projectiles that hit across heights, pierce, stop at
// terrain faces, and a thrown arc that lands on a ledge and explodes there.

#include "rpg/abilities/abilities.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/combat/hostility.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/anim/animator.hpp"
#include "sim/assets/asset_manager.hpp"
#include "sim/input/devices.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/player_control.hpp"
#include "sim/scene/scene.hpp"
#include "sim/scene/shadow.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

using namespace obskur;
using rpg::AbilityPhase;
using rpg::UseResult;

namespace {

constexpr float kDt = 1.0f / 60.0f;

rpg::AbilityDef ability(std::string id, std::string effects, std::string cost = {},
                        double cooldown = 0.0) {
    rpg::AbilityDef d;
    d.id = std::move(id);
    d.effects = std::move(effects);
    d.cost = std::move(cost);
    d.cooldown = cooldown;
    return d;
}

rpg::ProjectileDef projectile(std::string id) {
    rpg::ProjectileDef p;
    p.id = std::move(id);
    return p;
}

physics::Body body(float radius, float height) {
    physics::Body b;
    b.radius = radius;
    b.height = height;
    return b;
}

// Three 16 × 24 frames: frame 1 starts the active phase and opens the swing, frame 2 closes
// both. No hit slices: the swing hits nothing, the test only follows the phases.
constexpr const char* kCast = R"({ "frames": [
   { "frame": { "x": 0, "y": 0, "w": 16, "h": 24 }, "duration": 100 },
   { "frame": { "x": 16, "y": 0, "w": 16, "h": 24 }, "duration": 100 },
   { "frame": { "x": 32, "y": 0, "w": 16, "h": 24 }, "duration": 100 } ],
 "meta": { "image": "cast.png",
   "frameTags": [ { "name": "cast", "from": 0, "to": 2, "direction": "forward", "repeat": "1",
                    "data": "1:ability:active 1:hitbox:on 2:hitbox:off 2:ability:recovery" } ] } })";

struct Arena {
    assets::AssetManager assets{{.workers = 0}};
    scene::Scene scene;
    input::Devices devices;
    std::shared_ptr<const rpg::StatSheet> sheet;
    std::unique_ptr<rpg::AbilitySystem> abilities;
    entt::entity hero = entt::null;
    std::vector<rpg::Hit> hits;
    std::vector<rpg::ProjectileLanded> landed;

    struct Sink {
        Arena* arena;
        void hit(const rpg::Hit& h) { arena->hits.push_back(h); }
        void land(const rpg::ProjectileLanded& l) { arena->landed.push_back(l); }
    } sink{this};

    explicit Arena(world::TileMap map = world::TileMap({.size = {16, 16}})) {
        scene.setAssets(&assets);
        scene.setMap(map);
        rpg::StatDef mp;
        mp.id = "mp";
        mp.value = 20.0;
        mp.resource = true;
        auto s = rpg::StatSheet::build(std::vector<rpg::StatDef>{mp});
        REQUIRE(s);
        sheet = std::make_shared<const rpg::StatSheet>(std::move(*s));

        std::vector<rpg::AbilityDef> defs;
        defs.push_back(ability("bolt", "projectile", "mp 10", 1.0));
        defs.back().projectile = "bolt";
        defs.back().startup = 0.1;
        defs.back().active = 0.1;
        defs.back().recovery = 0.2;
        defs.push_back(ability("pierce", "projectile"));
        defs.back().projectile = "lance";
        defs.back().startup = 0.0;
        defs.push_back(ability("ricochet", "projectile"));
        defs.back().projectile = "ricochet";
        defs.back().startup = 0.0;
        defs.push_back(ability("bomb", "projectile"));
        defs.back().projectile = "bomb";
        defs.back().inputAim = "cursor";
        defs.back().startup = 0.0;
        defs.push_back(ability("roll", "dash", {}, 0.5));
        defs.back().startup = 0.0;
        defs.back().iframes = 0.25;
        defs.push_back(ability("step", "dash dodge"));
        defs.back().inputAim = "move";
        defs.back().cancelInto = "bolt roll";
        defs.back().dashTime = .12;
        defs.back().dashSpeed = 100;
        for (const auto* mode : {"evade", "pose"}) {
            auto dash = ability(mode, "dash dodge");
            dash.inputAim = mode;
            dash.startup = 0;
            defs.push_back(dash);
        }
        defs.push_back(ability("cast", "hitbox"));
        defs.back().clip = "cast";
        defs.push_back(ability("slam", "area"));
        defs.back().startup = 0.0;
        defs.back().areaRadius = 20.0;
        for (const auto& effect : {"parry", "dodge"}) {
            auto guard = ability(effect, effect, "mp 3");
            guard.startup = 2 * kDt;
            guard.active = kDt;
            guard.recovery = 4 * kDt;
            guard.parryStagger = 6 * kDt;
            guard.combo = "bolt, roll";
            defs.push_back(guard);
        }
        auto block = ability("block", "parry", "mp 2");
        block.startup = 0.0;
        block.active = kDt;
        block.parryStagger = 0.0;
        defs.push_back(block);
        auto counter = ability("counter", "parry projectile", "mp 4");
        counter.clip = "cast";
        counter.projectile = "bolt";
        counter.combo = "roll";
        defs.push_back(counter);
        std::vector<rpg::ProjectileDef> shots{projectile("bolt"), projectile("lance"),
                                              projectile("bomb"), projectile("ricochet")};
        shots[3].bounce = 1;
        shots[1].pierce = 1;
        shots[2].arc = true;
        shots[2].gravity = 400.0;
        shots[2].speed = 80.0;
        shots[2].areaRadius = 10.0;
        std::vector<std::string> errors;
        auto lib = rpg::AbilityLibrary::build(defs, shots, &errors);
        REQUIRE_MESSAGE(lib.has_value(), (errors.empty() ? std::string() : errors.front()));
        std::vector<rpg::FactionDef> factions(1);
        factions[0].id = "player";
        auto table = rpg::FactionTable::build(factions);
        REQUIRE(table);
        abilities = std::make_unique<rpg::AbilitySystem>(
            scene, std::make_shared<const rpg::AbilityLibrary>(std::move(*lib)),
            std::make_shared<const rpg::FactionTable>(std::move(*table)));
        scene.events().sink<rpg::Hit>().connect<&Sink::hit>(sink);
        scene.events().sink<rpg::ProjectileLanded>().connect<&Sink::land>(sink);

        hero = scene.spawn({40.0f, 40.0f, 0.0f});
        auto& reg = scene.registry();
        reg.emplace<physics::Body>(hero, body(4.0f, 16.0f));
        reg.emplace<rpg::Hurtbox>(hero);
        reg.emplace<rpg::Attacker>(hero);
        reg.emplace<rpg::Faction>(hero, rpg::Faction{"player"});
        reg.emplace<rpg::Stats>(hero, rpg::Stats{rpg::StatBlock(sheet)});
        auto& known = reg.emplace<rpg::Abilities>(hero);
        known.known =
            "bolt pierce ricochet bomb roll step evade pose cast slam parry dodge counter block";
    }
    entt::entity target(glm::vec3 at, float height = 16.0f) {
        const entt::entity e = scene.spawn(at);
        scene.registry().emplace<physics::Body>(e, body(4.0f, height));
        scene.registry().emplace<rpg::Hurtbox>(e);
        return e;
    }
    void run(int steps) {
        for (int i = 0; i < steps; ++i) {
            scene.input().latch(devices);
            scene.step(kDt);
        }
    }
    rpg::Abilities& a() { return scene.registry().get<rpg::Abilities>(hero); }
    double mp() { return scene.registry().get<rpg::Stats>(hero).block.current("mp"); }
    UseResult use(std::string_view id, std::optional<glm::vec3> aim = std::nullopt) {
        return abilities->use(hero, id, aim);
    }
    std::size_t projectiles() { return scene.registry().view<rpg::Projectile>().size(); }
};

} // namespace

TEST_CASE("abilities: costs parse and records are checked") {
    std::vector<std::pair<std::string, double>> cost;
    CHECK(rpg::parseCost("mp 10, stamina 2.5", cost));
    CHECK(cost == std::vector<std::pair<std::string, double>>{{"mp", 10.0}, {"stamina", 2.5}});
    std::string error;
    cost.clear();
    CHECK_FALSE(rpg::parseCost("mp", cost, &error));
    CHECK_FALSE(rpg::parseCost("mp lots", cost, &error));
    CHECK(error == "'mp lots' is not <stat> <amount>");

    std::vector<rpg::AbilityDef> defs{ability("a", "projectile fly"), ability("b", "status")};
    defs[0].projectile = "nothing";
    std::vector<std::string> errors;
    CHECK_FALSE(rpg::AbilityLibrary::build(defs, {}, &errors));
    CHECK(errors ==
          std::vector<std::string>{
              "a: fly is not an effect (hitbox, projectile, dash, area, status, dodge, parry)",
              "a: projectile nothing is not a projectile",
              "b: the status effect needs selfStatus"});

    // With a stat sheet, a cost must name one of its resource stats.
    rpg::StatDef mp;
    mp.id = "mp";
    mp.value = 20.0;
    mp.resource = true;
    rpg::StatDef str;
    str.id = "str";
    str.value = 5.0;
    const auto sheet = rpg::StatSheet::build(std::vector<rpg::StatDef>{mp, str});
    REQUIRE(sheet);
    const std::vector<rpg::AbilityDef> costly{ability("ok", "dash", "mp 5"),
                                              ability("typo", "dash", "pm 5"),
                                              ability("flat", "dash", "str 1")};
    errors.clear();
    CHECK(rpg::AbilityLibrary::build(costly, {}, &errors)); // no sheet: only parsed
    CHECK_FALSE(rpg::AbilityLibrary::build(costly, {}, &errors, &*sheet));
    CHECK(errors == std::vector<std::string>{"typo: cost: pm is not a stat",
                                             "flat: cost: str is not a resource stat"});
    errors.clear();
    CHECK(rpg::AbilityLibrary::build(std::span(costly).first(1), {}, &errors, &*sheet));
}

TEST_CASE("abilities: cost, phases, busy and cooldown") {
    Arena arena;
    CHECK(arena.use("nothing") == UseResult::Unknown);
    CHECK(arena.use("bolt", glm::vec3{100.0f, 40.0f, 0.0f}) == UseResult::Used);
    CHECK(arena.mp() == doctest::Approx(10.0));
    CHECK(arena.a().phase == AbilityPhase::Startup);
    CHECK(arena.use("roll") == UseResult::Busy);
    CHECK(arena.projectiles() == 0);
    arena.run(6); // 0.1 s: startup over, the bolt flies
    CHECK(arena.a().phase == AbilityPhase::Active);
    CHECK(arena.projectiles() == 1);
    arena.run(18); // active 0.1 + recovery 0.2
    CHECK(arena.a().phase == AbilityPhase::Idle);
    CHECK(arena.use("bolt") == UseResult::Cooldown); // 1 s from the start
    arena.run(36);
    CHECK(arena.use("bolt") == UseResult::Used);
    CHECK(arena.mp() == doctest::Approx(0.0));
    arena.run(90);
    CHECK(arena.use("bolt") == UseResult::Cost);
    // Staggered actors cannot act, and a stagger cancels a running ability.
    arena.scene.registry().emplace<rpg::Stagger>(arena.hero, rpg::Stagger{1.0f});
    CHECK(arena.use("slam") == UseResult::Unable);
}

TEST_CASE("abilities: a clip's frame events start the active and recovery phases") {
    Arena arena;
    auto parsed = anim::parseAseprite(kCast, "cast.json");
    REQUIRE(parsed);
    const auto sheet = arena.assets.add<anim::SpriteSheet>("cast.json", std::move(*parsed));
    auto& reg = arena.scene.registry();
    reg.emplace<scene::Sprite>(arena.hero);
    auto& anim = reg.emplace<anim::Animator>(arena.hero);
    anim.sheet = sheet.id();
    // The hitbox system opens and closes the swing on the clip's hitbox events.
    rpg::HitboxSystem hitboxes(
        arena.scene, std::make_shared<const rpg::FactionTable>(*rpg::FactionTable::build({})));
    CHECK(arena.use("cast") == UseResult::Used);
    CHECK(arena.a().eventDriven);
    CHECK(arena.a().clipSwing);
    arena.run(3); // 50 ms: frame 0 (the record's startup time does not apply)
    CHECK(arena.a().phase == AbilityPhase::Startup);
    arena.run(4); // ~117 ms: frame 1
    CHECK(arena.a().phase == AbilityPhase::Active);
    CHECK(reg.get<rpg::Attacker>(arena.hero).swinging);
    arena.run(6); // ~217 ms: frame 2
    CHECK(arena.a().phase == AbilityPhase::Recovery);
    CHECK_FALSE(reg.get<rpg::Attacker>(arena.hero).swinging);
    arena.run(13); // recovery 0.2 s
    CHECK(arena.a().phase == AbilityPhase::Idle);
    REQUIRE(arena.use("cast") == UseResult::Used);
    arena.run(7);
    CHECK(arena.a().phase == AbilityPhase::Active);
    arena.run(20);
    CHECK(arena.a().phase == AbilityPhase::Idle);
}

TEST_CASE("abilities: an aimed arc targets the floor and ordinary bindings ignore the cursor") {
    Arena arena;
    auto& reg = arena.scene.registry();
    reg.emplace<rpg::PlayerController>(arena.hero).facing = scene::Facing::East;
    bool targeted = false;
    SUBCASE("aimed arc") {
        arena.a().bindings = "attack bomb";
        targeted = true;
    }
    SUBCASE("legacy straight shot") {
        arena.a().bindings = "attack pierce";
    }
    arena.devices.keyDown(13); // J
    arena.scene.input().latch(arena.devices, glm::vec2{40, 80});
    arena.scene.step(kDt);
    REQUIRE(arena.projectiles() == 1);
    if (targeted) {
        REQUIRE(arena.a().aim);
        CHECK(*arena.a().aim == glm::vec3{40, 80, 0});
    } else {
        CHECK_FALSE(arena.a().aim);
    }
}

TEST_CASE("abilities: movement variants lock travel on press and preserve explicit script aim") {
    Arena arena;
    auto& reg = arena.scene.registry();
    reg.emplace<rpg::PlayerController>(arena.hero).facing = scene::Facing::East;
    arena.a().bindings = "dodge step";
    glm::vec2 expected = rpg::facingDirection(scene::Facing::East);
    SUBCASE("no movement rolls forward") {
        arena.devices.keyDown(14);
    }
    SUBCASE("diagonal travel does not turn with later input") {
        arena.devices.keyDown(26); // W
        arena.devices.keyDown(4); // A
        arena.devices.keyDown(14);
        expected = scene::screenToWorldDirection({-1, -1});
    }
    SUBCASE("script target wins") {
        arena.devices.keyDown(26);
        REQUIRE(arena.use("step", glm::vec3{40, 60, 0}) == UseResult::Used);
        expected = {0, 1};
    }
    arena.run(1);
    CHECK_FALSE(reg.any_of<rpg::DefenseWindow, rpg::Knockback>(arena.hero));
    arena.devices.keyUp(26);
    arena.devices.keyUp(4);
    arena.devices.keyDown(22); // S
    arena.run(5);
    REQUIRE(reg.all_of<rpg::DefenseWindow, rpg::Knockback>(arena.hero));
    const auto& burst = reg.get<rpg::Knockback>(arena.hero);
    CHECK(burst.velocity.x == doctest::Approx(expected.x * 100.f));
    CHECK(burst.velocity.y == doctest::Approx(expected.y * 100.f));
    CHECK(burst.time == doctest::Approx(.12f));
    REQUIRE(arena.abilities->cancel(arena.hero));
    CHECK_FALSE(arena.a().dashDirection);
    CHECK_FALSE(reg.all_of<rpg::DefenseWindow>(arena.hero));
}

TEST_CASE("abilities: games choose a forward or backward dodge at rest without a sprite") {
    Arena arena;
    auto& reg = arena.scene.registry();
    reg.emplace<rpg::PlayerController>(arena.hero).facing = scene::Facing::East;
    auto expected = rpg::facingDirection(scene::Facing::East);
    SUBCASE("pose falls back to controller facing") {
        arena.a().bindings = "dodge pose";
    }
    SUBCASE("evade moves backward at rest") {
        arena.a().bindings = "dodge evade";
        expected = -expected;
    }
    SUBCASE("evade follows movement when moving") {
        arena.a().bindings = "dodge evade";
        arena.devices.keyDown(26);
        expected = rpg::facingDirection(scene::Facing::North);
    }
    arena.devices.keyDown(14);
    arena.run(1);
    REQUIRE(arena.a().dashDirection);
    CHECK(*arena.a().dashDirection == expected);
}

TEST_CASE("abilities: immediate replacements check affordability and cooldown before cancelling") {
    Arena arena;
    REQUIRE(arena.use("step") == UseResult::Used);
    arena.a().cooldowns["roll"] = .3f;
    CHECK(arena.use("roll") == UseResult::Cooldown);
    CHECK(arena.use("slam") == UseResult::Busy);
    CHECK(arena.a().current == "step");
    CHECK(arena.a().phase == AbilityPhase::Startup);
    arena.run(6);
    auto& reg = arena.scene.registry();
    reg.get<rpg::Stats>(arena.hero).block.damage("mp", 18);
    CHECK(arena.use("bolt") == UseResult::Cost);
    CHECK(arena.a().current == "step");
    CHECK(reg.all_of<rpg::DefenseWindow>(arena.hero));
    arena.a().cooldowns.clear();
    CHECK(arena.use("roll") == UseResult::Used);
    CHECK_FALSE(reg.all_of<rpg::DefenseWindow>(arena.hero));
    CHECK(arena.a().current == "roll");
}

TEST_CASE("abilities: even a fractional dash reaches its authored distance and stops") {
    Arena arena;
    rpg::CombatSystem combat(arena.scene, *rpg::DamageRules::make({}));
    auto& reg = arena.scene.registry();
    const auto& t = reg.get<scene::Transform>(arena.hero);
    float duration = .12f;
    SUBCASE("less than one tick") {
        duration = kDt * .5f;
    }
    SUBCASE("several ticks with a fractional tail") {}
    reg.emplace<rpg::Knockback>(arena.hero, rpg::Knockback{{100, 0}, duration, duration, true});
    arena.run(12);
    CHECK(t.x == doctest::Approx(40.f + 100.f * duration));
    CHECK_FALSE(reg.all_of<rpg::Knockback>(arena.hero));
    CHECK(reg.get<physics::Body>(arena.hero).velocity == glm::vec2{});
}

TEST_CASE("abilities: reject unknown or incompatible input modes and bad dash parameters") {
    auto def = ability("step", "dash dodge");
    const auto valid = [&] {
        return rpg::AbilityLibrary::build(std::span(&def, 1), {}).has_value();
    };
    def.cancelInto = "absent";
    CHECK_FALSE(valid());
    def.cancelInto.clear();
    def.inputAim = "pose";
    CHECK(valid());
    def.inputAim = "misspelled";
    CHECK_FALSE(valid());
    def.inputAim = "cursor";
    CHECK_FALSE(valid());
    def.inputAim = "evade";
    CHECK(valid());
    def.effects = "dodge";
    CHECK_FALSE(valid());
    def.effects = "dash";
    for (double bad :
         {0., -1., std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::max()}) {
        def.dashSpeed = bad;
        CHECK_FALSE(valid());
    }
    def.dashSpeed = 120;
    def.dashTime = 0;
    CHECK_FALSE(valid());
}

TEST_CASE("abilities: the dodge roll dashes with invulnerability frames") {
    Arena arena;
    arena.scene.registry().emplace<rpg::PlayerController>(arena.hero).facing = scene::Facing::East;
    rpg::CombatSystem combat(arena.scene, *rpg::DamageRules::make({}));
    arena.a().bindings = "attack slam, dodge roll";
    const auto x0 = arena.scene.registry().get<scene::Transform>(arena.hero);
    arena.devices.keyDown(14); // key:K, dodge
    arena.run(1);
    arena.devices.keyUp(14);
    CHECK(arena.a().current == "roll");
    CHECK(arena.scene.registry().all_of<rpg::Knockback, rpg::Invulnerable>(arena.hero));
    CHECK_FALSE(arena.scene.registry().get<rpg::Hurtbox>(arena.hero).enabled);
    arena.run(12); // 0.2 s
    const auto& x1 = arena.scene.registry().get<scene::Transform>(arena.hero);
    const glm::vec2 moved{x1.x - x0.x, x1.y - x0.y};
    // 160 units/s for 0.2 s, screen-east: world (1, −1)/√2.
    CHECK(std::sqrt(moved.x * moved.x + moved.y * moved.y) == doctest::Approx(32.0f).epsilon(0.1));
    CHECK(moved.x > 0.0f);
    CHECK(moved.y < 0.0f);
    arena.run(6);
    CHECK_FALSE(arena.scene.registry().any_of<rpg::Knockback, rpg::Invulnerable>(arena.hero));
    CHECK(arena.scene.registry().get<rpg::Hurtbox>(arena.hero).enabled);
}

TEST_CASE("projectiles hit across heights, pierce, and stop at terrain faces") {
    // A wall: column x = 8 (world x 128–144) one level up.
    world::TileMap map({.size = {16, 16}});
    map.fillLevel({8, 0}, {1, 16}, 1);
    Arena arena(map);
    // In the bolt's path along y = 40: a tall target, a short one under its height (8 ± 3).
    const entt::entity tall = arena.target({70.0f, 40.0f, 0.0f});
    const entt::entity shorty = arena.target({90.0f, 40.0f, 0.0f}, 4.0f);
    const entt::entity behind = arena.target({110.0f, 40.0f, 0.0f});
    REQUIRE(arena.use("bolt", glm::vec3{200.0f, 40.0f, 0.0f}) == UseResult::Used);
    arena.run(40);
    REQUIRE(arena.hits.size() == 1);
    CHECK(arena.hits[0].target == tall);
    CHECK(arena.hits[0].hitbox == "projectile:bolt");
    CHECK(arena.hits[0].point.z == doctest::Approx(8.0f));
    CHECK(arena.projectiles() == 0);

    // The lance pierces one target: tall and behind, never the short one; then the wall stops it.
    arena.hits.clear();
    REQUIRE(arena.use("pierce", glm::vec3{200.0f, 40.0f, 0.0f}) == UseResult::Used);
    arena.run(60);
    REQUIRE(arena.hits.size() == 2);
    CHECK(arena.hits[0].target == tall);
    CHECK(arena.hits[1].target == behind);
    (void)shorty;
    CHECK(arena.landed.empty()); // used up by its second hit

    // Past the targets (y = 60), the wall at x = 128 stops it.
    REQUIRE(arena.use("pierce", glm::vec3{200.0f, 60.0f, 0.0f}) == UseResult::Used);
    arena.run(60);
    REQUIRE(arena.landed.size() == 1);
    CHECK(arena.landed[0].wall);
    CHECK(arena.landed[0].position.x < 128.0f);
    CHECK(arena.landed[0].position.x > 120.0f);
}

TEST_CASE("projectiles stop at props and bounce off them, and fly over low ones") {
    Arena arena;
    auto& reg = arena.scene.registry();
    const auto prop = [&](glm::vec3 at, physics::FootprintShape shape, float height) {
        const entt::entity e = arena.scene.spawn(at);
        physics::Body b = body(6.0f, height);
        b.shape = shape;
        b.halfExtents = {6.0f, 6.0f};
        b.dynamic = false;
        reg.emplace<physics::Body>(e, b);
        return e;
    };
    // A crate (box) on the lance's path along y = 40, a low step (2 high) along y = 90 and a
    // pillar (circle) along y = 140.
    const entt::entity crate = prop({100.0f, 40.0f, 0.0f}, physics::FootprintShape::Box, 16.0f);
    prop({100.0f, 90.0f, 0.0f}, physics::FootprintShape::Box, 2.0f);
    const entt::entity pillar =
        prop({100.0f, 140.0f, 0.0f}, physics::FootprintShape::Circle, 32.0f);
    const auto fire = [&](std::string_view ability, glm::vec3 from, glm::vec3 aim) {
        auto& t = reg.get<scene::Transform>(arena.hero);
        t.x = from.x;
        t.y = from.y;
        arena.run(1);
        REQUIRE(arena.use(ability, aim) == UseResult::Used);
    };

    fire("pierce", {40.0f, 40.0f, 0.0f}, {200.0f, 40.0f, 0.0f});
    arena.run(40);
    REQUIRE(arena.landed.size() == 1);
    CHECK(arena.landed[0].wall);
    CHECK(arena.landed[0].prop == crate);
    CHECK(arena.landed[0].position.x < 100.0f - 6.0f);
    CHECK(arena.landed[0].position.x > 100.0f - 6.0f - 3.0f - 4.0f); // one step short at most
    CHECK(arena.projectiles() == 0);

    // At 8 ± 3 high, it passes over the 2-high step.
    arena.landed.clear();
    fire("pierce", {40.0f, 90.0f, 0.0f}, {200.0f, 90.0f, 0.0f});
    float past = 0.0f;
    for (int i = 0; i < 40; ++i) {
        arena.run(1);
        for (const entt::entity e : reg.view<rpg::Projectile, scene::Transform>()) {
            past = std::max(past, reg.get<scene::Transform>(e).x);
        }
    }
    CHECK(past > 120.0f);
    for (const rpg::ProjectileLanded& l : arena.landed) CHECK(l.prop == entt::null);

    // The ricochet bounces off the pillar once and comes back the way it came.
    arena.landed.clear();
    fire("ricochet", {40.0f, 140.0f, 0.0f}, {200.0f, 140.0f, 0.0f});
    const entt::entity shot = reg.view<rpg::Projectile>().front();
    float furthest = 0.0f;
    for (int i = 0; i < 30 && arena.landed.empty(); ++i) {
        arena.run(1);
        if (reg.valid(shot) && reg.all_of<rpg::Projectile>(shot)) {
            furthest = std::max(furthest, reg.get<scene::Transform>(shot).x);
        }
    }
    CHECK(arena.landed.empty());
    REQUIRE(reg.all_of<rpg::Projectile>(shot));
    CHECK(furthest < 100.0f - 6.0f);
    CHECK(reg.get<rpg::Projectile>(shot).velocity.x < 0.0f);
    CHECK(reg.get<rpg::Projectile>(shot).bounceLeft == 0);
    (void)pillar;
}

TEST_CASE("a thrown arc lands on a ledge and explodes there") {
    // The ledge: cells (6..7, 2..3), world 96–128 × 32–64, one level (16) up.
    world::TileMap map({.size = {16, 16}});
    map.fillLevel({6, 2}, {2, 2}, 1);
    Arena arena(map);
    const entt::entity onLedge = arena.target({112.0f, 48.0f, 16.0f});
    const entt::entity below = arena.target({90.0f, 70.0f, 0.0f});
    arena.run(1);
    REQUIRE(arena.scene.registry().get<scene::Transform>(onLedge).z == doctest::Approx(16.0f));
    // Aimed just short of the target, so it lands rather than hitting it in the air.
    REQUIRE(arena.use("bomb", glm::vec3{104.0f, 48.0f, 16.0f}) == UseResult::Used);
    const entt::entity bomb = arena.scene.registry().view<rpg::Projectile>().front();
    CHECK(arena.scene.registry().all_of<scene::BlobShadow>(bomb));
    float peak = 0.0f;
    for (int i = 0; i < 120 && arena.landed.empty(); ++i) {
        arena.run(1);
        if (arena.scene.registry().valid(bomb) &&
            arena.scene.registry().all_of<scene::Transform>(bomb)) {
            peak = std::max(peak, arena.scene.registry().get<scene::Transform>(bomb).z);
        }
    }
    REQUIRE(arena.landed.size() == 1);
    const rpg::ProjectileLanded& l = arena.landed[0];
    CHECK_FALSE(l.wall);
    CHECK(l.position.z == doctest::Approx(16.0f));
    CHECK(l.position.x >= 96.0f);
    CHECK(l.position.x < 128.0f);
    CHECK(l.position.y >= 32.0f);
    CHECK(l.position.y < 64.0f);
    CHECK(peak > 24.0f); // it arced above the ledge
    arena.run(1);
    // The explosion hits the target on the ledge, not the one below.
    REQUIRE(arena.hits.size() == 1);
    CHECK(arena.hits[0].target == onLedge);
    CHECK(arena.hits[0].hitbox == "area");
    (void)below;
}

TEST_CASE("abilities: an incomplete phase pair falls back to timed recovery") {
    Arena arena;
    std::string json(kCast);
    const auto at = json.find("2:ability:recovery");
    REQUIRE(at != std::string::npos);
    json.erase(at, std::string("2:ability:recovery").size());
    auto parsed = anim::parseAseprite(json, "cast.json");
    REQUIRE(parsed);
    auto sheet = arena.assets.add<anim::SpriteSheet>("cast.json", std::move(*parsed));
    auto& reg = arena.scene.registry();
    reg.emplace<scene::Sprite>(arena.hero);
    reg.emplace<anim::Animator>(arena.hero).sheet = sheet.id();
    REQUIRE(arena.use("cast") == UseResult::Used);
    CHECK_FALSE(arena.a().eventDriven);
    arena.run(35);
    CHECK(arena.a().phase == AbilityPhase::Idle);
}

TEST_CASE("abilities: stagger before an active marker cannot reopen a cancelled swing") {
    Arena arena;
    auto parsed = anim::parseAseprite(kCast, "cast.json");
    REQUIRE(parsed);
    const auto sheet = arena.assets.add<anim::SpriteSheet>("cast.json", std::move(*parsed));
    auto& reg = arena.scene.registry();
    reg.emplace<scene::Sprite>(arena.hero);
    reg.emplace<anim::Animator>(arena.hero).sheet = sheet.id();
    rpg::HitboxSystem hitboxes(arena.scene, nullptr);
    REQUIRE(arena.use("cast") == UseResult::Used);
    arena.run(3);
    reg.emplace<rpg::Stagger>(arena.hero, rpg::Stagger{1.0f});
    arena.run(5);
    CHECK(arena.a().phase == AbilityPhase::Idle);
    CHECK_FALSE(reg.get<rpg::Attacker>(arena.hero).swinging);
}

TEST_CASE("abilities: defense samples contact one tick before, on and after the parry") {
    for (const std::string action : {"parry", "dodge"}) {
        for (int tick : {1, 2, 3}) {
            CAPTURE(action);
            CAPTURE(tick);
            Arena arena;
            rpg::DamageRulesDef rules;
            rules.formula = "5";
            rules.healthStat = "mp";
            rules.hitstop = 0.0;
            rpg::CombatSystem combat(arena.scene, *rpg::DamageRules::make(rules));
            const auto source = arena.target({20, 40, 0});
            auto& reg = arena.scene.registry();
            struct Listener {
                std::vector<rpg::Parried> events;
                void record(const rpg::Parried& p) { events.push_back(p); }
            } listener;
            arena.scene.events().sink<rpg::Parried>().connect<&Listener::record>(listener);
            REQUIRE(arena.use(action) == UseResult::Used);
            arena.run(tick);
            const bool defended = tick == 2;
            const bool parry = defended && action == "parry";
            CHECK(reg.all_of<rpg::DefenseWindow>(arena.hero) == defended);
            rpg::Hit hit;
            hit.attacker = source;
            hit.target = arena.hero;
            arena.scene.events().enqueue(hit);
            arena.run(1);
            CHECK(arena.mp() == doctest::Approx(defended ? 17 : 12));
            CHECK(reg.all_of<rpg::Stagger>(source) == parry);
            CHECK(listener.events.size() == (parry ? 1u : 0u));
            if (parry) {
                REQUIRE_FALSE(listener.events.empty());
                CHECK(listener.events.front().attacker == source);
                CHECK(listener.events.front().defender == arena.hero);
                REQUIRE(reg.all_of<rpg::Stagger>(source));
                CHECK(reg.get<rpg::Stagger>(source).time == doctest::Approx(5 * kDt));
                arena.run(6);
                CHECK_FALSE(reg.all_of<rpg::Stagger>(source));
            }
            arena.scene.events().sink<rpg::Parried>().disconnect<&Listener::record>(listener);
        }
    }
}

TEST_CASE("abilities: recovery branches check eligibility before charging exactly once") {
    Arena arena;
    REQUIRE(arena.use("parry") == UseResult::Used);
    CHECK(arena.use("roll") == UseResult::Busy);
    arena.run(2);
    CHECK(arena.use("bolt") == UseResult::Busy);
    arena.run(1);
    REQUIRE(arena.a().phase == AbilityPhase::Recovery);
    CHECK(arena.use("slam") == UseResult::Busy);
    arena.a().cooldowns["roll"] = 1.0f;
    CHECK(arena.use("roll") == UseResult::Cooldown);
    const auto remaining = arena.a().phaseLeft;
    SUBCASE("accepted") {
        REQUIRE(arena.use("bolt") == UseResult::Used);
        CHECK(arena.use("bolt") == UseResult::Busy);
        CHECK(arena.mp() == doctest::Approx(7));
        arena.run(6);
        CHECK(arena.projectiles() == 1);
        CHECK(arena.abilities->cancel(arena.hero));
        CHECK_FALSE(arena.abilities->cancel(arena.hero));
        CHECK(arena.projectiles() == 1);
        CHECK(arena.use("bolt") == UseResult::Cooldown);
        CHECK(arena.mp() == doctest::Approx(7));
    }
    SUBCASE("unaffordable") {
        arena.scene.registry().get<rpg::Stats>(arena.hero).block.damage("mp", 10);
        CHECK(arena.use("bolt") == UseResult::Cost);
        CHECK(arena.a().current == "parry");
        CHECK(arena.a().phaseLeft == remaining);
        CHECK(arena.mp() == doctest::Approx(7));
        CHECK_FALSE(arena.a().cooldowns.contains("bolt"));
    }
}

TEST_CASE("abilities: interrupting a clip discards pending markers and preserves paid costs") {
    Arena arena;
    auto parsed = anim::parseAseprite(kCast, "cast.json");
    REQUIRE(parsed);
    const auto sheet = arena.assets.add<anim::SpriteSheet>("cast.json", std::move(*parsed));
    auto& reg = arena.scene.registry();
    reg.emplace<scene::Sprite>(arena.hero);
    reg.emplace<anim::Animator>(arena.hero).sheet = sheet.id();
    reg.get<rpg::Attacker>(arena.hero).status = "original";
    rpg::HitboxSystem hitboxes(arena.scene, nullptr);
    REQUIRE(arena.use("counter") == UseResult::Used);
    arena.run(6); // animation has just queued the active marker for the next gameplay phase
    CHECK(arena.a().phase == AbilityPhase::Startup);
    REQUIRE(reg.get<rpg::Attacker>(arena.hero).swinging);
    SUBCASE("cancel and restart before consuming the marker") {
        REQUIRE(arena.abilities->cancel(arena.hero));
        CHECK_FALSE(reg.get<rpg::Attacker>(arena.hero).swinging);
        CHECK(reg.get<rpg::Attacker>(arena.hero).status == "original");
        REQUIRE(arena.use("counter") == UseResult::Used);
        arena.run(1);
        CHECK(arena.a().phase == AbilityPhase::Startup);
        CHECK(arena.projectiles() == 0);
        CHECK(arena.mp() == doctest::Approx(12));
        arena.run(6);
        CHECK(arena.projectiles() == 1);
        REQUIRE(reg.all_of<rpg::DefenseWindow>(arena.hero));
        arena.run(6);
        CHECK_FALSE(reg.all_of<rpg::DefenseWindow>(arena.hero));
        CHECK(arena.a().phase == AbilityPhase::Recovery);
        CHECK(arena.use("roll") == UseResult::Used);
    }
    SUBCASE("stagger on the marker") {
        reg.emplace<rpg::Stagger>(arena.hero, rpg::Stagger{1.0f});
        arena.run(1);
        CHECK(arena.projectiles() == 0);
        CHECK(arena.mp() == doctest::Approx(16));
        CHECK_FALSE(reg.get<rpg::Attacker>(arena.hero).swinging);
        CHECK_FALSE(reg.any_of<rpg::DefenseWindow>(arena.hero));
    }
    SUBCASE("new clip takes ownership") {
        reg.get<anim::Animator>(arena.hero).play("walk");
        arena.run(1);
        CHECK(arena.projectiles() == 0);
        CHECK(reg.get<anim::Animator>(arena.hero).clip == "walk");
        CHECK(arena.a().phase == AbilityPhase::Idle);
    }
}

TEST_CASE("abilities: invalid timings, ambiguous costs and missing combo targets are rejected") {
    auto def = ability("guard", "parry");
    const auto valid = [&] {
        return rpg::AbilityLibrary::build(std::span(&def, 1), {}).has_value();
    };
    CHECK(valid());
    for (auto field :
         {&rpg::AbilityDef::startup, &rpg::AbilityDef::active, &rpg::AbilityDef::recovery,
          &rpg::AbilityDef::parryStagger, &rpg::AbilityDef::iframes, &rpg::AbilityDef::dashTime,
          &rpg::AbilityDef::cooldown}) {
        const double previous = def.*field;
        for (double bad :
             {-1.0, std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::max()}) {
            def.*field = bad;
            CHECK_FALSE(valid());
        }
        def.*field = previous;
    }
    def.combo = "guard, missing";
    CHECK_FALSE(valid());
    def.combo = "guard";
    CHECK(valid());
    def.effects = "dodge parry";
    CHECK_FALSE(valid());
    def.effects = "dodge";
    for (const auto* cost : {"mp 4 mp 4", "mp nan", "mp inf"}) {
        def.cost = cost;
        CHECK_FALSE(valid());
    }
}

TEST_CASE("abilities: an instant one-tick block covers the input tick without staggering") {
    Arena arena;
    auto& reg = arena.scene.registry();
    const auto source = arena.target({20, 40, 0});
    reg.emplace<rpg::PlayerController>(arena.hero);
    arena.a().bindings = "interact block";
    rpg::DamageRulesDef rules;
    rules.formula = "5";
    rules.healthStat = "mp";
    rules.hitstop = 0;
    rpg::CombatSystem combat(arena.scene, *rpg::DamageRules::make(rules));
    arena.scene.systems().add(scene::Phase::Combat, "incoming", [&](scene::SystemContext& ctx) {
        rpg::Hit hit;
        hit.attacker = source;
        hit.target = arena.hero;
        ctx.events.enqueue(hit);
    });
    arena.devices.keyDown(8); // E
    arena.run(1);
    CHECK(reg.all_of<rpg::DefenseWindow>(arena.hero));
    CHECK_FALSE(reg.all_of<rpg::Stagger>(source));
    arena.run(1);
    CHECK_FALSE(reg.all_of<rpg::DefenseWindow>(arena.hero));
    CHECK(arena.mp() == doctest::Approx(18));
    arena.run(1);
    CHECK(arena.mp() == doctest::Approx(13));
    arena.scene.systems().remove("incoming");
}

TEST_CASE("abilities: cancelling active defense removes only its own protection") {
    Arena arena;
    auto& reg = arena.scene.registry();
    CHECK_FALSE(arena.abilities->cancel(entt::null));
    REQUIRE(arena.use("dodge") == UseResult::Used);
    arena.run(2);
    REQUIRE(reg.all_of<rpg::DefenseWindow>(arena.hero));
    reg.emplace<rpg::Invulnerable>(arena.hero, rpg::Invulnerable{0.5f});
    REQUIRE(arena.abilities->cancel(arena.hero));
    CHECK_FALSE(reg.all_of<rpg::DefenseWindow>(arena.hero));
    CHECK(reg.all_of<rpg::Invulnerable>(arena.hero));
    CHECK(arena.mp() == doctest::Approx(17));
}

TEST_CASE("abilities: overlapping protection does not counter or shorten a longer stagger") {
    Arena arena;
    auto& reg = arena.scene.registry();
    rpg::CombatSystem combat(arena.scene, *rpg::DamageRules::make({}));
    const auto source = arena.target({20, 40, 0});
    REQUIRE(arena.use("parry") == UseResult::Used);
    arena.run(2);
    REQUIRE(reg.all_of<rpg::DefenseWindow>(arena.hero));
    rpg::Hit hit;
    hit.attacker = source;
    hit.target = arena.hero;
    reg.emplace<rpg::Invulnerable>(arena.hero, rpg::Invulnerable{0.5f});
    arena.scene.events().trigger(hit);
    CHECK_FALSE(reg.all_of<rpg::Stagger>(source));
    reg.remove<rpg::Invulnerable>(arena.hero);
    reg.emplace<rpg::Stagger>(source, rpg::Stagger{1.0f});
    arena.scene.events().trigger(hit);
    CHECK(reg.get<rpg::Stagger>(source).time == doctest::Approx(1.0f));
}

TEST_CASE("a bolt passes allies and stops at the provoked one") {
    Arena arena;
    auto& reg = arena.scene.registry();
    auto ally = arena.target({70, 40, 0});
    auto guard = arena.target({90, 40, 0});
    reg.emplace<rpg::Faction>(ally, rpg::Faction{"player"});
    reg.emplace<rpg::Faction>(guard, rpg::Faction{"player"});
    reg.emplace<rpg::Provoked>(guard, arena.hero);
    REQUIRE(arena.use("bolt", glm::vec3{200, 40, 0}) == UseResult::Used);
    arena.run(40);
    REQUIRE(arena.hits.size() == 1);
    CHECK(arena.hits[0].target == guard);
}
