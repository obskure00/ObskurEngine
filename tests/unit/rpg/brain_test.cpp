// Brains (roadmap M13.3): Brain records, and every stock state transition in a scene with
// perception, steering and paths.

#include "rpg/ai/brain.hpp"
#include "rpg/ai/nav_grid.hpp"
#include "rpg/ai/perception.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/combat/hitboxes.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include <algorithm>
#include <memory>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

using namespace obskur;
using physics::Body;
using rpg::Brain;
using rpg::BrainDef;
using rpg::Perception;

namespace {

constexpr float kDt = 1.0f / 60.0f;

glm::vec3 at(float cx, float cy) {
    return {(cx + 0.5f) * 16.0f, (cy + 0.5f) * 16.0f, 0.0f};
}

// 32×16 cells, a level-2 plateau at x = 14..15, y = 0..9 (a wall to hide behind).
world::TileMap arenaMap() {
    world::TileMapDesc d;
    d.size = {32, 16};
    world::TileMap map(d);
    map.fillLevel({14, 0}, {2, 10}, 2);
    return map;
}

BrainDef def(std::string id, std::string calm) {
    BrainDef d;
    d.id = std::move(id);
    d.calm = std::move(calm);
    d.attackRange = 24.0;
    d.strafeTime = 0.4;
    d.searchTime = 0.5;
    return d;
}

std::shared_ptr<const rpg::BrainLibrary> library(std::vector<BrainDef> defs) {
    std::vector<std::string> errors;
    auto lib = rpg::BrainLibrary::build(defs, &errors);
    REQUIRE(lib);
    return std::make_shared<const rpg::BrainLibrary>(std::move(*lib));
}

struct World {
    scene::Scene scene;
    std::shared_ptr<const rpg::NavGrid> grid;
    std::unique_ptr<rpg::PerceptionSystem> perception;
    std::unique_ptr<rpg::BrainSystem> brains;
    std::vector<std::string> changes;
    std::vector<rpg::BrainAttack> attacks;

    explicit World(std::vector<BrainDef> defs) {
        const world::TileMap map = arenaMap();
        scene.setMap(map);
        grid = std::make_shared<const rpg::NavGrid>(rpg::NavGrid::build(map, {}, rpg::NavAgent{}));
        perception = std::make_unique<rpg::PerceptionSystem>(scene, nullptr);
        brains = std::make_unique<rpg::BrainSystem>(scene, library(std::move(defs)), grid);
        rpg::addSteering(scene);
        scene.events().sink<rpg::BrainChanged>().connect<&World::onChanged>(*this);
        scene.events().sink<rpg::BrainAttack>().connect<&World::onAttack>(*this);
    }
    ~World() {
        scene.events().sink<rpg::BrainChanged>().disconnect<&World::onChanged>(*this);
        scene.events().sink<rpg::BrainAttack>().disconnect<&World::onAttack>(*this);
    }
    void onChanged(const rpg::BrainChanged& c) { changes.push_back(c.from + ">" + c.to); }
    void onAttack(const rpg::BrainAttack& a) { attacks.push_back(a); }

    entt::entity monster(glm::vec3 pos, std::string brain, glm::vec2 facing = {1.0f, 0.0f}) {
        const entt::entity e = scene.spawn(pos);
        auto& reg = scene.registry();
        reg.emplace<Body>(e);
        reg.emplace<rpg::Faction>(e, "monsters");
        reg.emplace<Perception>(e).facing = facing;
        reg.emplace<Brain>(e).def = std::move(brain);
        return e;
    }
    entt::entity hero(glm::vec3 pos) {
        const entt::entity e = scene.spawn(pos);
        scene.registry().emplace<Body>(e);
        scene.registry().emplace<rpg::Faction>(e, "player");
        return e;
    }
    Brain& brain(entt::entity e) { return scene.registry().get<Brain>(e); }
    glm::vec3 pos(entt::entity e) {
        const auto& t = scene.registry().get<scene::Transform>(e);
        return {t.x, t.y, t.z};
    }
    void run(int steps) {
        for (int i = 0; i < steps; ++i) scene.step(kDt);
    }
    // Runs until the brain is in `state` (at most `steps`); whether it got there.
    bool runUntil(entt::entity e, std::string_view state, int steps = 900) {
        for (int i = 0; i < steps; ++i) {
            if (brain(e).state == state) return true;
            scene.step(kDt);
        }
        return brain(e).state == state;
    }
    bool saw(std::string_view change) const {
        return std::find(changes.begin(), changes.end(), change) != changes.end();
    }
};

} // namespace

TEST_CASE("brain records: abilities, ranges and checks") {
    BrainDef d = def("grunt", "patrol");
    d.abilities = "slash 3, bolt";
    d.ranges = "bolt 40-120";
    auto lib = library({d});
    const auto* b = lib->find("grunt");
    REQUIRE(b);
    REQUIRE(b->attacks.size() == 2);
    CHECK(b->attacks[0].ability == "slash");
    CHECK(b->attacks[0].weight == 3.0);
    CHECK(b->attacks[0].maxRange == 24.0);
    CHECK(b->attacks[1].minRange == 40.0);
    CHECK(b->attacks[1].maxRange == 120.0);

    BrainDef bad = def("bad", "idle");
    bad.abilities = "slash x";
    bad.ranges = "bolt 1-2, slash 9";
    bad.combat = "patrol";
    std::vector<std::string> errors;
    CHECK_FALSE(rpg::BrainLibrary::build(std::vector<BrainDef>{bad}, &errors));
    CHECK(errors.size() == 4);
    CHECK(rpg::stockGroup("strafe") == rpg::BrainGroup::Alert);
    CHECK(rpg::stockGroup("dance") == rpg::BrainGroup::None);
}

TEST_CASE("brain: idle, chase, attack, strafe, investigate, return") {
    World w({def("grunt", "idle")});
    const entt::entity m = w.monster(at(4, 12), "grunt");
    w.run(1);
    CHECK(w.brain(m).state == "idle");
    const entt::entity h = w.hero(at(11, 12)); // 112 away, in sight
    CHECK(w.runUntil(m, "chase", 10));
    CHECK(w.runUntil(m, "attack"));
    CHECK(w.saw("chase>attack"));
    REQUIRE_FALSE(w.attacks.empty());
    CHECK(w.attacks[0].target == h);
    CHECK(glm::length(glm::vec2(w.pos(m)) - glm::vec2(w.pos(h))) <= 24.5f);
    CHECK(w.runUntil(m, "strafe", 60));
    CHECK(w.runUntil(m, "chase", 60));
    CHECK(w.saw("attack>strafe"));
    CHECK(w.saw("strafe>chase"));

    // The hero disappears behind the plateau and is forgotten: search, then go home.
    w.scene.registry().get<Perception>(m).memory = 0.1f;
    w.scene.teleport(h, at(20, 2));
    CHECK(w.runUntil(m, "investigate", 120));
    CHECK(w.runUntil(m, "return", 600));
    CHECK(w.runUntil(m, "idle", 900));
    CHECK(glm::length(glm::vec2(w.pos(m)) - glm::vec2(at(4, 12))) <= 8.5f);
}

TEST_CASE("brain: hearing a footstep sends an idle brain to investigate") {
    World w({def("grunt", "idle")});
    // Facing away from the hero, who walks on the far side of the plateau.
    const entt::entity m = w.monster(at(13, 4), "grunt", {-1.0f, 0.0f});
    const entt::entity h = w.hero(at(16, 4));
    w.scene.registry().emplace<rpg::Footsteps>(h);
    w.scene.systems().add(scene::Phase::Gameplay, "walk", [&](scene::SystemContext& ctx) {
        ctx.registry.get<Body>(h).velocity = {0.0f, 30.0f};
    });
    CHECK(w.runUntil(m, "investigate", 60));
    CHECK(w.saw("idle>investigate"));
    CHECK(w.scene.registry().get<Perception>(m).target == entt::null);
    CHECK(w.brain(m).search.x > at(15, 0).x);
}

TEST_CASE("brain: wander, patrol and guard") {
    World w({def("wanderer", "wander"), def("walker", "patrol"), def("sentry", "guard")});
    const entt::entity wa = w.monster(at(4, 4), "wanderer");
    const entt::entity pa = w.monster(at(4, 12), "walker");
    w.brain(pa).patrol = "72 200; 200 200; 200 248";
    const entt::entity gu = w.monster(at(24, 12), "sentry");

    float wanderFar = 0.0f;
    float nearA = 1e9f, nearB = 1e9f, nearC = 1e9f;
    for (int i = 0; i < 900; ++i) {
        w.run(1);
        const float d = glm::length(glm::vec2(w.pos(wa)) - glm::vec2(at(4, 4)));
        wanderFar = std::max(wanderFar, d);
        CHECK(d <= 48.0f + 16.0f);
        const glm::vec2 p = glm::vec2(w.pos(pa));
        nearA = std::min(nearA, glm::length(p - glm::vec2{72, 200}));
        nearB = std::min(nearB, glm::length(p - glm::vec2{200, 200}));
        nearC = std::min(nearC, glm::length(p - glm::vec2{200, 248}));
    }
    CHECK(wanderFar > 4.0f);
    CHECK(nearB < 4.0f);
    CHECK(nearC < 4.0f);
    CHECK(w.brain(pa).patrolIndex != 1); // it has gone round

    // The sentry, pushed away, walks back.
    CHECK(w.brain(gu).state == "guard");
    w.scene.teleport(gu, at(27, 14));
    w.run(300);
    CHECK(glm::length(glm::vec2(w.pos(gu)) - glm::vec2(at(24, 12))) <= 8.5f);
}

TEST_CASE("brain: the leash, fleeing and death") {
    BrainDef leashed = def("leashed", "idle");
    leashed.leash = 48.0;
    leashed.attackRange = 0.0; // never attacks
    BrainDef coward = def("coward", "idle");
    coward.fleeBelow = 0.5;
    World w({leashed, coward});

    const entt::entity m = w.monster(at(4, 12), "leashed");
    w.hero(at(10, 12));
    CHECK(w.runUntil(m, "chase", 10));
    CHECK(w.runUntil(m, "return", 300));
    CHECK(w.saw("chase>return"));

    // Low health: flee from the hero.
    const entt::entity c = w.monster(at(8, 14), "coward");
    w.scene.registry().get<Perception>(c).sightRange = 400.0f;
    std::vector<rpg::StatDef> defs(1);
    defs[0].id = "hp";
    defs[0].value = 10.0;
    defs[0].resource = true;
    auto sheet = rpg::StatSheet::build(defs);
    REQUIRE(sheet);
    auto& stats = w.scene.registry().emplace<rpg::Stats>(
        c, rpg::Stats{rpg::StatBlock(std::make_shared<const rpg::StatSheet>(std::move(*sheet)))});
    stats.block.setCurrent("hp", 3.0);
    CHECK(w.runUntil(c, "flee", 30));
    const float before = glm::length(glm::vec2(w.pos(c)) - glm::vec2(at(10, 12)));
    w.run(60);
    CHECK(glm::length(glm::vec2(w.pos(c)) - glm::vec2(at(10, 12))) > before + 10.0f);

    w.scene.registry().emplace<rpg::Dead>(c);
    w.run(1);
    CHECK(w.brain(c).state == "dead");
    CHECK(w.saw("flee>dead"));
}

TEST_CASE("brain: custom states inherit their group's transitions") {
    World w({def("dancer", "dance")});
    int entered = 0;
    rpg::CustomState dance;
    dance.group = rpg::BrainGroup::Calm;
    dance.enter = [&](rpg::BrainContext&) { ++entered; };
    dance.update = [](rpg::BrainContext& bc) -> std::optional<std::string> {
        if (bc.brain.stateTime > 0.5f) return std::string("idle");
        return std::nullopt;
    };
    w.brains->addState("dance", dance);
    CHECK(w.brains->hasState("dance"));
    const entt::entity m = w.monster(at(4, 12), "dancer");
    w.run(1);
    CHECK(w.brain(m).state == "dance");
    CHECK(entered == 1);
    CHECK(w.runUntil(m, "idle", 60));
    CHECK(w.saw("dance>idle"));

    // Back to dancing, then a target: the calm group's transition applies.
    w.brain(m).state = "dance";
    w.hero(at(10, 12));
    CHECK(w.runUntil(m, "chase", 10));
    CHECK(w.saw("dance>chase"));
}
