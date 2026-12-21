// Enemies, spawners and bosses (roadmap M13.4): records, spawning around a spawner, the respawn
// rules across map reloads through the world state, experience and loot on death, and boss
// phases with the boss bar.

#include "rpg/ai/brain.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/ai/perception.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/combat/hitboxes.hpp"
#include "rpg/items/items.hpp"
#include "rpg/state/world_state.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/map_loader.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include <memory>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

using namespace obskur;
using rpg::EnemyDef;
using rpg::EnemySystem;
using rpg::Spawner;

namespace {

constexpr float kDt = 1.0f / 60.0f;

std::shared_ptr<const rpg::StatSheet> sheet() {
    std::vector<rpg::StatDef> defs(2);
    defs[0].id = "hp";
    defs[0].value = 10.0;
    defs[0].resource = true;
    defs[0].deathAtZero = true;
    defs[1].id = "attack";
    defs[1].value = 5.0;
    auto s = rpg::StatSheet::build(defs);
    REQUIRE(s);
    return std::make_shared<const rpg::StatSheet>(std::move(*s));
}

EnemyDef enemy(std::string id, std::string stats = "hp 20") {
    EnemyDef d;
    d.id = std::move(id);
    d.stats = std::move(stats);
    d.experience = 7;
    return d;
}

std::shared_ptr<const rpg::EnemyLibrary> library() {
    EnemyDef slime = enemy("slime");
    slime.loot = "slime";
    EnemyDef golem = enemy("golem", "hp 100");
    golem.boss = true;
    golem.name = "Stone Golem";
    golem.brain = "golem";
    golem.phases = "0.25 golem_last, 0.5 golem_rage";
    rpg::EncounterDef pack;
    pack.id = "pack";
    pack.enemies = "slime 3, golem";
    pack.min = 2;
    pack.max = 3;
    std::vector<std::string> errors;
    auto lib = rpg::EnemyLibrary::build(std::vector<EnemyDef>{slime, golem},
                                        std::vector<rpg::EncounterDef>{pack}, &errors);
    REQUIRE(lib);
    return std::make_shared<const rpg::EnemyLibrary>(std::move(*lib));
}

std::shared_ptr<const rpg::ItemLibrary> items() {
    rpg::ItemDef goo;
    goo.id = "goo";
    rpg::LootTableDef loot;
    loot.id = "slime";
    loot.guaranteed = "goo x2";
    auto lib = rpg::ItemLibrary::build(std::vector<rpg::ItemDef>{goo},
                                       std::vector<rpg::LootTableDef>{loot});
    REQUIRE(lib);
    return std::make_shared<const rpg::ItemLibrary>(std::move(*lib));
}

// One map's worth of scene: a spawner from "the map" (persistent id 9 on map 1234).
struct Level {
    scene::Scene scene;
    EnemySystem enemies;
    entt::entity spawner = entt::null;

    Level(rpg::WorldState* world, Spawner s)
        : enemies((scene.setMap(world::TileMap(world::TileMapDesc{.size = {16, 16}})), scene),
                  library(), sheet(), items(), world) {
        rpg::addStatSystems(scene);
        spawner = scene.spawn({128.0f, 128.0f, 0.0f});
        scene.registry().emplace<Spawner>(spawner, std::move(s));
        scene.registry().emplace<scene::PersistentId>(spawner, 1234u, 9u);
    }
    std::vector<entt::entity> alive() {
        std::vector<entt::entity> out;
        for (const auto [e, en] : scene.registry().view<rpg::Enemy>().each()) {
            if (!en.defeated) out.push_back(e);
        }
        return out;
    }
    void kill(entt::entity e) { scene.registry().get<rpg::Stats>(e).block.damage("hp", 1000.0); }
    void run(int steps) {
        for (int i = 0; i < steps; ++i) scene.step(kDt);
    }
};

Spawner spawnerOf(std::string enemyId, int count, std::string respawn) {
    Spawner s;
    s.enemy = std::move(enemyId);
    s.count = count;
    s.respawn = std::move(respawn);
    s.respawnTime = 60.0f;
    s.leash = 90.0f;
    return s;
}

} // namespace

TEST_CASE("enemy records: stats, phases, encounters and their checks") {
    const auto lib = library();
    const auto* golem = lib->enemy("golem");
    REQUIRE(golem);
    REQUIRE(golem->phases.size() == 2);
    CHECK(golem->phases[0].below == 0.5); // highest first
    CHECK(golem->phases[0].brain == "golem_rage");
    CHECK(golem->stats[0] == std::pair<std::string, double>{"hp", 100.0});
    const auto* pack = lib->encounter("pack");
    REQUIRE(pack);
    CHECK(pack->enemies[1] == std::pair<std::string, double>{"golem", 1.0});
    Rng rng(5);
    for (int i = 0; i < 20; ++i) {
        const auto roll = lib->roll(*pack, rng);
        CHECK(roll.size() >= 2);
        CHECK(roll.size() <= 3);
    }

    EnemyDef bad = enemy("bad", "hp lots");
    bad.phases = "1.5 x, 0.5";
    rpg::EncounterDef worse;
    worse.id = "worse";
    worse.enemies = "ghost";
    worse.min = 3;
    worse.max = 1;
    std::vector<std::string> errors;
    CHECK_FALSE(rpg::EnemyLibrary::build(std::vector<EnemyDef>{bad},
                                         std::vector<rpg::EncounterDef>{worse}, &errors));
    CHECK(errors.size() == 5);
    CHECK_FALSE(scene::isStoredOnlyClass("Spawner")); // spawners now spawn (as Spawner.json)
}

TEST_CASE("spawners: a never-respawn enemy killed stays gone when the map is loaded again") {
    rpg::WorldState world;
    {
        Level level(&world, spawnerOf("slime", 2, "never"));
        level.run(1);
        const auto alive = level.alive();
        REQUIRE(alive.size() == 2);
        // Around the spawner, homed there, with its leash and full health.
        for (const entt::entity e : alive) {
            const auto& t = level.scene.registry().get<scene::Transform>(e);
            CHECK(glm::length(glm::vec2(t.x, t.y) - glm::vec2(128.0f, 128.0f)) ==
                  doctest::Approx(16.0f));
            CHECK(level.scene.registry().get<rpg::Stats>(e).block.current("hp") == 20.0);
            CHECK(level.scene.registry().get<rpg::Faction>(e).id == "monsters");
        }
        level.kill(alive[0]);
        level.run(2);
        CHECK(level.alive().size() == 1);
        CHECK(world.integer("spawner.1234.9.killed") == 1);
    }
    // The map again: one slime, not two.
    Level again(&world, spawnerOf("slime", 2, "never"));
    again.run(1);
    REQUIRE(again.alive().size() == 1);
    again.kill(again.alive()[0]);
    again.run(2);
    Level third(&world, spawnerOf("slime", 2, "never"));
    third.run(1);
    CHECK(third.alive().empty());
}

TEST_CASE("spawners: a persistent encounter rolls the whole group once") {
    rpg::WorldState world;
    Spawner s;
    s.encounter = "pack";
    {
        Level level(&world, s);
        level.run(1);
        const auto alive = level.alive();
        REQUIRE(alive.size() >= 2);
        REQUIRE(alive.size() <= 3);
        for (auto e : alive) level.kill(e);
        level.run(2);
        CHECK(level.alive().empty());
    }
    Level again(&world, s);
    again.run(1);
    CHECK(again.alive().empty());
}

TEST_CASE("spawners: a spawner's enemies go when it does (the map unloads)") {
    rpg::WorldState world;
    Level level(&world, spawnerOf("slime", 2, "never"));
    level.run(1);
    const auto alive = level.alive();
    REQUIRE(alive.size() == 2);
    level.scene.registry().destroy(level.spawner);
    for (const entt::entity e : alive) CHECK_FALSE(level.scene.registry().valid(e));
}

TEST_CASE("spawners: re-entry brings everyone back; timed respawns wait in play time") {
    rpg::WorldState world;
    {
        Level level(&world, spawnerOf("slime", 1, "reentry"));
        level.run(1);
        level.kill(level.alive()[0]);
        level.run(2);
        CHECK(level.alive().empty());
    }
    {
        Level level(&world, spawnerOf("slime", 1, "reentry"));
        level.run(1);
        CHECK(level.alive().size() == 1);
    }

    rpg::WorldState timed;
    {
        Level level(&timed, spawnerOf("slime", 1, "time"));
        level.run(1);
        level.kill(level.alive()[0]);
        level.run(2);
        CHECK(level.alive().empty());
    }
    timed.advance(30.0);
    {
        Level level(&timed, spawnerOf("slime", 1, "time"));
        level.run(1);
        CHECK(level.alive().empty()); // 30 of 60 seconds
        level.run(60 * 31);           // the rest of the wait, in play
        CHECK(level.alive().size() == 1);
    }
    rpg::WorldState later;
    {
        Level level(&later, spawnerOf("slime", 1, "time"));
        level.run(1);
        level.kill(level.alive()[0]);
        level.run(2);
    }
    later.advance(61.0);
    Level level(&later, spawnerOf("slime", 1, "time"));
    level.run(1);
    CHECK(level.alive().size() == 1);
}

TEST_CASE("enemies: experience to the last attacker and loot on death") {
    Level level(nullptr, spawnerOf("slime", 1, "never"));
    std::vector<rpg::EnemyDefeated> defeated;
    struct Sink {
        std::vector<rpg::EnemyDefeated>* out;
        void on(const rpg::EnemyDefeated& d) { out->push_back(d); }
    } sink{&defeated};
    level.scene.events().sink<rpg::EnemyDefeated>().connect<&Sink::on>(sink);
    int granted = 0;
    entt::entity grantedTo = entt::null;
    level.enemies.grantExperience = [&](entt::entity who, int xp) {
        granted += xp;
        grantedTo = who;
    };
    level.run(1);
    const entt::entity slime = level.alive()[0];
    const entt::entity hero = level.scene.spawn({100.0f, 100.0f, 0.0f});
    rpg::Damaged hit;
    hit.attacker = hero;
    hit.target = slime;
    hit.amount = 3;
    level.scene.events().enqueue(hit);
    level.run(1);
    level.kill(slime);
    level.run(2);
    REQUIRE(defeated.size() == 1);
    CHECK(defeated[0].enemy == "slime");
    CHECK(defeated[0].experience == 7);
    CHECK(defeated[0].killer == hero);
    CHECK(granted == 7);
    CHECK(grantedTo == hero);
    int goo = 0;
    for (const auto [e, p] : level.scene.registry().view<rpg::Pickup>().each()) {
        if (p.item == "goo") goo += p.count;
    }
    CHECK(goo == 2);
    level.scene.events().sink<rpg::EnemyDefeated>().disconnect<&Sink::on>(sink);
}

TEST_CASE("bosses: phases switch brains and the bar follows the engaged boss") {
    Level level(nullptr, spawnerOf("golem", 1, "never"));
    level.run(1);
    const entt::entity golem = level.alive()[0];
    auto& reg = level.scene.registry();
    CHECK(reg.all_of<rpg::Boss>(golem));
    CHECK(reg.get<rpg::Brain>(golem).def == "golem");
    CHECK_FALSE(level.enemies.bossBar()); // not engaged

    reg.get<rpg::Brain>(golem).state = "chase";
    auto bar = level.enemies.bossBar();
    REQUIRE(bar);
    CHECK(bar->name == "Stone Golem");
    CHECK(bar->fraction == doctest::Approx(1.0f));

    reg.get<rpg::Stats>(golem).block.damage("hp", 60.0);
    level.run(1);
    CHECK(reg.get<rpg::Boss>(golem).phase == 1);
    CHECK(reg.get<rpg::Brain>(golem).def == "golem_rage");
    reg.get<rpg::Brain>(golem).state = "chase";
    bar = level.enemies.bossBar();
    REQUIRE(bar);
    CHECK(bar->fraction == doctest::Approx(0.4f));
    CHECK(bar->phase == 1);
    reg.get<rpg::Stats>(golem).block.damage("hp", 30.0);
    level.run(1);
    CHECK(reg.get<rpg::Brain>(golem).def == "golem_last");
    level.kill(golem);
    level.run(2);
    CHECK_FALSE(level.enemies.bossBar());
}
