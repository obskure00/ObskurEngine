// The party (roadmap M13.6): roster, leader switching, followers and ally brains in combat.

#include "rpg/actors/controller.hpp"
#include "rpg/ai/brain.hpp"
#include "rpg/ai/nav_grid.hpp"
#include "rpg/ai/perception.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/party/party.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>
#include <glm/geometric.hpp>

#include <memory>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

using namespace obskur;
using physics::Body;
using rpg::Brain;
using rpg::Follower;
using rpg::Party;
using rpg::PartyMember;
using rpg::PlayerController;

namespace {

constexpr float kDt = 1.0f / 60.0f;

glm::vec3 at(float cx, float cy) {
    return {(cx + 0.5f) * 16.0f, (cy + 0.5f) * 16.0f, 0.0f};
}

struct Events {
    std::vector<rpg::LeaderChanged> leaders;
    std::vector<rpg::PartyChanged> roster;
    void onLeader(const rpg::LeaderChanged& c) { leaders.push_back(c); }
    void onRoster(const rpg::PartyChanged& c) { roster.push_back(c); }
};

glm::vec3 positionOf(const scene::Scene& s, entt::entity e) {
    const auto& t = s.registry().get<scene::Transform>(e);
    return {t.x, t.y, t.z};
}

} // namespace

TEST_CASE("party: the leader has control and the camera, the others follow with ally brains") {
    scene::Scene scene;
    Events ev;
    scene.events().sink<rpg::LeaderChanged>().connect<&Events::onLeader>(ev);
    scene.events().sink<rpg::PartyChanged>().connect<&Events::onRoster>(ev);
    auto& reg = scene.registry();
    const entt::entity a = scene.spawn(at(1, 1));
    const entt::entity b = scene.spawn(at(2, 1));
    const entt::entity c = scene.spawn(at(3, 1));
    for (const entt::entity e : {a, b, c}) reg.emplace<Body>(e);
    reg.emplace<PartyMember>(c, PartyMember{.name = "@pc.c", .brain = "", .spacing = 30.0f});

    Party party(scene);
    REQUIRE(party.join(a));
    reg.get<PlayerController>(a).speed = 70.0f; // the player's tuning
    REQUIRE(party.join(b));
    REQUIRE(party.join(c));
    CHECK_FALSE(party.join(b));
    CHECK(party.members().size() == 3);
    CHECK(party.leader() == a);
    CHECK(reg.all_of<PlayerController>(a));
    CHECK_FALSE(reg.any_of<Follower, Brain>(a));
    CHECK(reg.get<Follower>(b).leader == a);
    CHECK(reg.get<Brain>(b).def == "ally"); // the default ally brain
    CHECK(reg.all_of<rpg::NavMover>(b));
    CHECK(reg.get<Follower>(c).leader == a);
    CHECK(reg.get<Follower>(c).spacing == 30.0f);
    CHECK_FALSE(reg.all_of<Brain>(c)); // no brain: it only follows
    REQUIRE(scene.camera().target());
    CHECK(*scene.camera().target() == a);

    // Switching swaps control and the camera, keeping the tuning.
    REQUIRE(party.setLeader(b));
    CHECK(party.leader() == b);
    CHECK(reg.get<PlayerController>(b).speed == 70.0f);
    CHECK_FALSE(reg.all_of<PlayerController>(a));
    CHECK_FALSE(reg.any_of<Follower, Brain, rpg::NavMover>(b));
    CHECK(reg.get<Follower>(a).leader == b);
    CHECK(reg.get<Brain>(a).def == "ally");
    CHECK(reg.get<Follower>(c).leader == b);
    CHECK(*scene.camera().target() == b);
    CHECK(party.cycle() == c);
    CHECK(party.cycle() == a);
    CHECK(party.cycle(-1) == c);
    scene.step(kDt); // delivers the events
    CHECK(ev.leaders.size() == 4);
    CHECK(ev.roster.size() == 3);

    // The leader leaves: the next member leads; the one who left is on its own.
    REQUIRE(party.leave(c));
    CHECK_FALSE(party.contains(c));
    CHECK_FALSE(reg.any_of<PlayerController, Follower, Brain>(c));
    CHECK(party.leader() == a); // c was last; the roster wraps
    CHECK(reg.all_of<PlayerController>(a));
    CHECK(reg.get<Follower>(b).leader == a);
    CHECK_FALSE(party.leave(c));
    CHECK_FALSE(party.setLeader(c));

    // A member destroyed by the game drops out on the next refresh.
    reg.destroy(b);
    party.refresh();
    CHECK(party.members().size() == 1);

    scene.events().sink<rpg::LeaderChanged>().disconnect<&Events::onLeader>(ev);
    scene.events().sink<rpg::PartyChanged>().disconnect<&Events::onRoster>(ev);
}

TEST_CASE("party: a companion follows the leader, fights an enemy and comes back") {
    scene::Scene scene;
    world::TileMapDesc d;
    d.size = {32, 16};
    const world::TileMap map(d);
    scene.setMap(map);
    auto grid = std::make_shared<const rpg::NavGrid>(rpg::NavGrid::build(map, {}, rpg::NavAgent{}));
    rpg::PerceptionSystem perception(scene, nullptr);
    rpg::BrainDef ally;
    ally.id = "ally";
    ally.calm = "follow";
    ally.combat = "chase";
    ally.attackRange = 20.0;
    ally.strafeTime = 0.0;
    ally.leash = 160.0;
    auto lib = rpg::BrainLibrary::build(std::vector<rpg::BrainDef>{ally});
    REQUIRE(lib);
    rpg::BrainSystem brains(scene, std::make_shared<const rpg::BrainLibrary>(std::move(*lib)),
                            grid);
    rpg::addSteering(scene);
    std::vector<rpg::BrainAttack> attacks;
    struct Sink {
        std::vector<rpg::BrainAttack>* out;
        void on(const rpg::BrainAttack& a) { out->push_back(a); }
    } sink{&attacks};
    scene.events().sink<rpg::BrainAttack>().connect<&Sink::on>(sink);

    auto& reg = scene.registry();
    const entt::entity hero = scene.spawn(at(2, 8));
    reg.emplace<Body>(hero);
    reg.emplace<rpg::Faction>(hero, "player");
    const entt::entity friendly = scene.spawn(at(1, 8));
    reg.emplace<Body>(friendly);
    reg.emplace<rpg::Faction>(friendly, "player");
    reg.emplace<rpg::Perception>(friendly).facing = {1.0f, 0.0f};
    Party party(scene);
    party.join(hero);
    party.join(friendly);
    REQUIRE(reg.get<Brain>(friendly).def == "ally");

    // The leader walks east; the companion follows along the trail.
    for (int i = 0; i < 90; ++i) {
        scene.teleport(hero, at(2.0f + float(i) * 0.08f, 8.0f));
        scene.step(kDt);
    }
    for (int i = 0; i < 60; ++i) scene.step(kDt); // it catches up once the leader stops
    CHECK(reg.get<Brain>(friendly).state == "follow");
    CHECK_FALSE(reg.get<Follower>(friendly).paused);
    CHECK(glm::distance(positionOf(scene, friendly), positionOf(scene, hero)) < 40.0f);
    CHECK(positionOf(scene, friendly).x > at(4, 8).x);

    // An enemy shows up ahead: the companion chases and attacks it.
    const entt::entity enemy = scene.spawn(at(14, 8));
    reg.emplace<Body>(enemy);
    reg.emplace<rpg::Faction>(enemy, "monsters");
    bool fought = false;
    for (int i = 0; i < 600 && !fought; ++i) {
        scene.step(kDt);
        fought = !attacks.empty();
    }
    REQUIRE(fought);
    CHECK(attacks.front().entity == friendly);
    CHECK(attacks.front().target == enemy);
    CHECK(reg.get<Follower>(friendly).paused); // the brain moves it while fighting

    // The enemy dies: the companion gives up the search and returns to following.
    reg.destroy(enemy);
    bool back = false;
    for (int i = 0; i < 900 && !back; ++i) {
        scene.step(kDt);
        back = reg.get<Brain>(friendly).state == "follow";
    }
    CHECK(back);
    CHECK_FALSE(reg.get<Follower>(friendly).paused);
    for (int i = 0; i < 300; ++i) scene.step(kDt);
    CHECK(glm::distance(positionOf(scene, friendly), positionOf(scene, hero)) < 40.0f);
    scene.events().sink<rpg::BrainAttack>().disconnect<&Sink::on>(sink);
}
