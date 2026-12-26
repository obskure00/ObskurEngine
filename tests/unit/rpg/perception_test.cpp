// Perception (roadmap M13.3): height-aware lines of sight, losing sight behind a cliff, the sight
// cone, hearing footsteps, memory and alert sharing.

#include "rpg/abilities/abilities.hpp"
#include "rpg/ai/perception.hpp"
#include "rpg/combat/hitboxes.hpp"
#include "rpg/combat/hostility.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <vector>

using namespace obskur;
using physics::Body;
using rpg::Perception;

namespace {

constexpr float kDt = 1.0f / 60.0f;

// 24×12 cells; a cliff (a level-2 plateau) at x = 10..11, y = 0..7; a low wall (level 1) at
// x = 6, y = 9..11.
world::TileMap arenaMap() {
    world::TileMapDesc d;
    d.size = {24, 12};
    world::TileMap map(d);
    map.fillLevel({10, 0}, {2, 8}, 2);
    map.fillLevel({6, 9}, {1, 3}, 1);
    return map;
}

glm::vec3 at(float cx, float cy) {
    return {(cx + 0.5f) * 16.0f, (cy + 0.5f) * 16.0f, 0.0f};
}

struct World {
    scene::Scene scene;
    rpg::PerceptionSystem perception;
    std::vector<rpg::Spotted> spotted;
    std::vector<rpg::LostSight> lost;
    std::vector<rpg::Alerted> alerted;

    World() : perception((scene.setMap(arenaMap()), scene), nullptr) {
        scene.events().sink<rpg::Spotted>().connect<&World::onSpotted>(*this);
        scene.events().sink<rpg::LostSight>().connect<&World::onLost>(*this);
        scene.events().sink<rpg::Alerted>().connect<&World::onAlerted>(*this);
    }
    ~World() {
        scene.events().sink<rpg::Spotted>().disconnect<&World::onSpotted>(*this);
        scene.events().sink<rpg::LostSight>().disconnect<&World::onLost>(*this);
        scene.events().sink<rpg::Alerted>().disconnect<&World::onAlerted>(*this);
    }
    void onSpotted(const rpg::Spotted& s) { spotted.push_back(s); }
    void onLost(const rpg::LostSight& s) { lost.push_back(s); }
    void onAlerted(const rpg::Alerted& s) { alerted.push_back(s); }

    entt::entity actor(glm::vec3 pos, std::string faction, glm::vec2 facing = {1.0f, 0.0f}) {
        const entt::entity e = scene.spawn(pos);
        scene.registry().emplace<Body>(e);
        scene.registry().emplace<rpg::Faction>(e, std::move(faction));
        if (facing != glm::vec2{0.0f, 0.0f}) {
            scene.registry().emplace<Perception>(e).facing = facing;
        }
        return e;
    }
    Perception& p(entt::entity e) { return scene.registry().get<Perception>(e); }
    void run(int steps) {
        for (int i = 0; i < steps; ++i) scene.step(kDt);
    }
};

} // namespace

TEST_CASE("line of sight: a cliff blocks it, a low wall does not, decks block under them") {
    const world::TileMap map = arenaMap();
    // Across the plateau at eye height: blocked.
    CHECK_FALSE(
        rpg::lineOfSight(map, {}, at(4, 4) + glm::vec3{0, 0, 20}, at(16, 4) + glm::vec3{0, 0, 19}));
    // Past its southern end: clear.
    CHECK(
        rpg::lineOfSight(map, {}, at(4, 8) + glm::vec3{0, 0, 20}, at(16, 8) + glm::vec3{0, 0, 19}));
    // Over the low wall (16 high) at eye height 20: clear; at knee height: blocked.
    CHECK(rpg::lineOfSight(map, {}, at(2, 10) + glm::vec3{0, 0, 20},
                           at(12, 10) + glm::vec3{0, 0, 19}));
    CHECK_FALSE(
        rpg::lineOfSight(map, {}, at(2, 10) + glm::vec3{0, 0, 8}, at(12, 10) + glm::vec3{0, 0, 8}));
    // From on top of the plateau, looking down past its edge: clear.
    CHECK(rpg::lineOfSight(map, {}, at(11, 4) + glm::vec3{0, 0, 52},
                           at(16, 4) + glm::vec3{0, 0, 10}));
    // A collider wall in the way.
    const std::vector<world::WallSegment> fence{{.a = {120.0f, 150.0f},
                                                 .b = {120.0f, 200.0f},
                                                 .zBottom = 0.0f,
                                                 .zTop = 40.0f,
                                                 .ledge = false}};
    CHECK_FALSE(rpg::lineOfSight(map, fence, at(4, 10) + glm::vec3{0, 0, 20},
                                 at(12, 10) + glm::vec3{0, 0, 19}));
    // Under a bridge deck (floor 1 at level 2, 24..32 thick): a line at height 28 is blocked.
    world::TileMapDesc d;
    d.size = {8, 3};
    d.floors = 2;
    world::TileMap bridge(d);
    bridge.fillLevel({0, 0}, {8, 3}, world::kHole, 1);
    bridge.fillLevel({3, 0}, {2, 3}, 2, 1);
    CHECK(rpg::lineOfSight(bridge, {}, at(0, 1) + glm::vec3{0, 0, 12},
                           at(7, 1) + glm::vec3{0, 0, 12}));
    CHECK_FALSE(rpg::lineOfSight(bridge, {}, at(0, 1) + glm::vec3{0, 0, 28},
                                 at(7, 1) + glm::vec3{0, 0, 28}));
}

TEST_CASE("perception: losing sight behind a cliff, then forgetting") {
    World w;
    const entt::entity monster = w.actor(at(7, 9), "monsters");
    w.p(monster).memory = 1.0f;
    const entt::entity hero = w.actor(at(13, 9), "player", {0.0f, 0.0f});
    w.run(2);
    CHECK(w.p(monster).target == hero);
    CHECK(w.p(monster).sees);
    REQUIRE(w.spotted.size() == 1);

    // The hero steps behind the plateau.
    w.scene.teleport(hero, at(13, 6));
    w.run(2);
    CHECK_FALSE(w.p(monster).sees);
    CHECK(w.p(monster).target == hero); // remembered
    CHECK(w.p(monster).lastKnown.y == doctest::Approx(at(13, 9).y));
    CHECK(w.lost.size() == 1);
    w.run(70);
    CHECK(w.p(monster).target == entt::null); // forgotten after a second
    CHECK(w.p(monster).hasLastKnown);
}

TEST_CASE("perception: a pursuit retains one opponent without revealing movement behind cover") {
    World w;
    const auto guard = w.actor(at(7, 9), "watch");
    const auto foe = w.actor(at(13, 9), "outlaws", {0, 0});
    w.run(2);
    REQUIRE(w.p(guard).target == foe);
    const auto rival = w.actor(at(9, 9), "wolves", {0, 0});
    SUBCASE("nearest remains the default") {
        w.run(1);
        CHECK(w.p(guard).target == rival);
    }
    SUBCASE("closer foe cannot steal the chase, controller can release it") {
        w.p(guard).holdTarget = true;
        w.run(3);
        CHECK(w.p(guard).target == foe);
        CHECK(w.spotted.size() == 1);
        w.p(guard).holdTarget = false;
        w.run(1);
        CHECK(w.p(guard).target == rival);
    }
    SUBCASE("memory expires and releases the chase") {
        w.p(guard).holdTarget = true;
        w.p(guard).memory = 0.1f;
        w.scene.teleport(foe, at(13, 6));
        w.run(2);
        CHECK_FALSE(w.p(guard).sees);
        CHECK(w.p(guard).target == foe);
        CHECK(w.p(guard).lastKnown == at(13, 9));
        w.scene.teleport(foe, at(12, 9));
        w.run(1);
        CHECK(w.p(guard).target == foe);
        CHECK(w.p(guard).sees);
        w.scene.teleport(foe, at(13, 6));
        w.run(8);
        CHECK(w.p(guard).target == rival);
    }
    SUBCASE("destruction releases immediately") {
        w.p(guard).holdTarget = true;
        w.scene.registry().destroy(foe);
        w.run(1);
        CHECK(w.p(guard).target == rival);
    }
    SUBCASE("peace releases immediately") {
        w.p(guard).holdTarget = true;
        w.scene.registry().get<rpg::Faction>(foe).id = "watch";
        w.run(1);
        CHECK(w.p(guard).target == rival);
    }
}

TEST_CASE("perception: the sight cone, close range and range") {
    World w;
    const entt::entity monster = w.actor(at(4, 10), "monsters", {1.0f, 0.0f});
    const entt::entity hero = w.actor(at(1, 10), "player", {0.0f, 0.0f}); // behind it
    w.run(1);
    CHECK(w.p(monster).target == entt::null);
    w.scene.teleport(hero, at(3, 10) - glm::vec3{4.0f, 0.0f, 0.0f}); // 20 away: still outside 16
    w.run(1);
    CHECK(w.p(monster).target == entt::null);
    w.scene.teleport(hero, at(3, 10) + glm::vec3{4.0f, 0.0f, 0.0f}); // 12 away: close range
    w.run(1);
    CHECK(w.p(monster).target == hero);
    // Too far ahead.
    World w2;
    const entt::entity m2 = w2.actor(at(0, 9), "monsters");
    w2.actor(at(18, 9), "player", {0.0f, 0.0f});
    w2.p(m2).sightRange = 300.0f;
    w2.run(1);
    CHECK(w2.p(m2).target != entt::null);
    w2.p(m2).sightRange = 200.0f;
    w2.p(m2).target = entt::null;
    w2.run(1);
    CHECK(w2.p(m2).target == entt::null);
}

TEST_CASE("perception: hearing a footstep, not an ally's") {
    World w;
    // The monster faces away from the plateau; the hero walks behind it, out of sight.
    const entt::entity monster = w.actor(at(9, 3), "monsters", {-1.0f, 0.0f});
    const entt::entity hero = w.actor(at(12, 3), "player", {0.0f, 0.0f});
    w.scene.registry().emplace<rpg::Footsteps>(hero);
    w.scene.systems().add(scene::Phase::Gameplay, "walk", [&](scene::SystemContext& ctx) {
        ctx.registry.get<Body>(hero).velocity = {0.0f, 40.0f};
    });
    bool heard = false;
    glm::vec3 noise{0.0f};
    for (int i = 0; i < 60 && !heard; ++i) {
        w.run(1);
        heard = w.p(monster).heard;
        noise = w.p(monster).noise;
    }
    CHECK(heard);
    CHECK(w.p(monster).noiseSource == hero);
    w.run(1);
    CHECK(w.p(monster).noiseSource == entt::null);
    CHECK(w.p(monster).target == entt::null); // heard, not seen
    CHECK(noise.x == doctest::Approx(at(12, 3).x).epsilon(0.05));

    // An ally's footsteps are not heard.
    World w2;
    const entt::entity m = w2.actor(at(9, 3), "monsters", {-1.0f, 0.0f});
    const entt::entity friendOf = w2.actor(at(12, 3), "monsters", {0.0f, 0.0f});
    w2.scene.registry().emplace<rpg::Footsteps>(friendOf);
    w2.scene.systems().add(scene::Phase::Gameplay, "walk", [&](scene::SystemContext& ctx) {
        ctx.registry.get<Body>(friendOf).velocity = {0.0f, 40.0f};
    });
    bool any = false;
    for (int i = 0; i < 60; ++i) {
        w2.run(1);
        any = any || w2.p(m).heard;
    }
    CHECK_FALSE(any);
}

TEST_CASE("perception: an alert is passed to allies in range") {
    World w;
    const entt::entity scout = w.actor(at(4, 9), "monsters", {1.0f, 0.0f});
    const entt::entity near = w.actor(at(4, 6), "monsters", {-1.0f, 0.0f}); // looks away
    const entt::entity far = w.actor(at(4, 0), "monsters", {-1.0f, 0.0f});
    w.p(far).sightRange = 0.0f;
    w.p(near).sightRange = 0.0f;
    const entt::entity hero = w.actor(at(10, 9), "player", {0.0f, 0.0f});
    w.run(2);
    CHECK(w.p(scout).target == hero);
    CHECK(w.p(near).target == hero);
    CHECK(w.p(near).alerted);
    CHECK_FALSE(w.p(near).sees);
    CHECK(w.p(far).target == entt::null); // 144 away, beyond 80
    REQUIRE(w.alerted.size() == 1);
    CHECK(w.alerted[0].by == scout);
}

TEST_CASE("sight tracks a shooter rather than their closer projectile") {
    World w;
    const auto guard = w.actor(at(4, 12), "monsters");
    const auto hero = w.actor(at(6, 12), "player", {0, 0});
    w.run(1);
    REQUIRE(w.p(guard).target == hero);
    const auto bolt = w.actor(at(5, 12), "player", {0, 0});
    w.scene.registry().emplace<rpg::Projectile>(bolt).owner = hero;
    w.run(1);
    CHECK(w.p(guard).target == hero);
    w.scene.registry().remove<rpg::Projectile>(bolt);
    w.run(1);
    CHECK(w.p(guard).target == bolt);
}

TEST_CASE("a provoked guard sees a specific ally as a threat") {
    World w;
    const auto guard = w.actor(at(7, 9), "guild");
    const auto bystander = w.actor(at(7, 8), "guild");
    w.p(guard).alertRadius = 60;
    const auto hero = w.actor(at(13, 9), "guild", {0, 0});
    w.run(2);
    CHECK_FALSE(w.p(guard).sees);
    w.scene.registry().emplace<rpg::Provoked>(guard, hero);
    w.run(2);
    CHECK(w.p(guard).target == hero);
    CHECK(w.p(guard).sees);
    CHECK(w.p(bystander).target == entt::null);
    w.scene.registry().remove<rpg::Provoked>(guard);
    w.run(2);
    CHECK(w.p(guard).target == entt::null);
    CHECK_FALSE(w.p(guard).sees);
}
