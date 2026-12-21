// Hit and hurt boxes (roadmap M12.6): hit:* slices become world boxes with a height span, a
// swing hits each hostile target once, misses a target on the ledge above, and ignores friendly
// factions.

#include "rpg/combat/hitboxes.hpp"
#include "rpg/combat/hostility.hpp"
#include "sim/anim/animator.hpp"
#include "sim/anim/graph.hpp"
#include "sim/assets/asset_manager.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <memory>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

using namespace obskur;
using rpg::Relation;

namespace {

// Three 16 × 24 frames of a slash to the east, foot at (8, 23); the blade slice spans columns
// 9–15 and rows 10–15 (8 to 14 units above the foot). Frame 1 opens the swing, frame 2 closes it.
constexpr const char* kSlash = R"({ "frames": [
   { "frame": { "x": 0, "y": 0, "w": 16, "h": 24 }, "duration": 100 },
   { "frame": { "x": 16, "y": 0, "w": 16, "h": 24 }, "duration": 100 },
   { "frame": { "x": 32, "y": 0, "w": 16, "h": 24 }, "duration": 100 } ],
 "meta": { "image": "slash.png",
   "frameTags": [ { "name": "slash_e", "from": 0, "to": 2, "direction": "forward",
                    "data": "1:hitbox:on 2:hitbox:off" } ],
   "slices": [
     { "name": "pivot", "keys": [ { "frame": 0, "bounds": { "x": 7, "y": 22, "w": 2, "h": 2 },
                                    "pivot": { "x": 1, "y": 1 } } ] },
     { "name": "hit:blade", "keys": [ { "frame": 0,
                                        "bounds": { "x": 9, "y": 10, "w": 7, "h": 6 } } ] } ] } })";

physics::Body small(float radius) {
    physics::Body b;
    b.radius = radius;
    return b;
}

struct Arena {
    assets::AssetManager assets{{.workers = 0}};
    assets::Handle<anim::SpriteSheet> sheet;
    scene::Scene scene;
    std::unique_ptr<rpg::HitboxSystem> system;
    entt::entity hero = entt::null;
    std::vector<std::string> hits;

    struct Sink {
        Arena* arena;
        void on(const rpg::Hit& h) {
            const auto* n = arena->scene.registry().try_get<scene::Name>(h.target);
            arena->hits.push_back((n != nullptr ? n->name : "?") + "#" + std::to_string(h.swing));
        }
    } sink{this};

    Arena() {
        auto parsed = anim::parseAseprite(kSlash, "slash.json");
        REQUIRE(parsed);
        sheet = assets.add<anim::SpriteSheet>("slash.json", std::move(*parsed));
        scene.setAssets(&assets);
        // Tile (6, 5), world y 80–96 just north of the hero, is a ledge one level (16) up.
        world::TileMap map({.size = {16, 16}});
        map.fillLevel({6, 5}, {1, 1}, 1);
        scene.setMap(map);
        std::vector<rpg::FactionDef> defs(3);
        defs[0].id = "player";
        defs[0].allies = "villagers";
        defs[1].id = "villagers";
        defs[2].id = "wildlife";
        defs[2].neutral = "player";
        auto factions = rpg::FactionTable::build(defs);
        REQUIRE(factions);
        system = std::make_unique<rpg::HitboxSystem>(
            scene, std::make_shared<const rpg::FactionTable>(std::move(*factions)));
        scene.events().sink<rpg::Hit>().connect<&Sink::on>(sink);
        hero = scene.spawn({100.0f, 100.0f, 0.0f});
        auto& reg = scene.registry();
        reg.emplace<scene::Sprite>(hero);
        auto& a = reg.emplace<anim::Animator>(hero);
        a.sheet = sheet.id();
        a.play("slash", anim::Direction::E);
        a.playing = false; // held on its first frame unless a test plays it
        reg.emplace<rpg::Attacker>(hero);
        reg.emplace<rpg::Faction>(hero, rpg::Faction{"player"});
        reg.emplace<physics::Body>(hero, small(1.0f)); // the shape is made on emplace
    }
    // A small target `ahead` world units to the screen-right of the hero (world (1, −1)/√2)
    // and `side` units in depth ((1, 1)/√2), so targets do not push each other.
    entt::entity target(const char* name, float ahead, float side, float z, const char* faction) {
        const glm::vec2 right{0.70710678f, -0.70710678f};
        const glm::vec2 depth{0.70710678f, 0.70710678f};
        const glm::vec2 at = glm::vec2(100.0f, 100.0f) + right * ahead + depth * side;
        const entt::entity e = scene.spawn({at.x, at.y, z});
        auto& reg = scene.registry();
        reg.emplace<scene::Name>(e, scene::Name{name});
        reg.emplace<physics::Body>(e, small(0.8f));
        reg.emplace<rpg::Hurtbox>(e);
        if (faction != nullptr) reg.emplace<rpg::Faction>(e, rpg::Faction{faction});
        return e;
    }
    entt::entity find(const char* name) {
        for (const auto [e, n] : scene.registry().view<scene::Name>().each()) {
            if (n.name == name) return e;
        }
        return entt::null;
    }
    void run(int steps) {
        for (int i = 0; i < steps; ++i) scene.step(1.0f / 60.0f);
    }
    rpg::Attacker& attacker() { return scene.registry().get<rpg::Attacker>(hero); }
};

} // namespace

TEST_CASE("hit slices become world boxes across the screen, in depth and in height") {
    auto sheet = anim::parseAseprite(kSlash, "slash.json");
    REQUIRE(sheet);
    const anim::Frame& f = sheet->frames[0];
    REQUIRE(f.pivot == glm::ivec2(8, 23));
    const auto boxes = rpg::hitboxesOf(f, false, {10.0f, 20.0f, 4.0f}, 8.0f);
    REQUIRE(boxes.size() == 1);
    const rpg::WorldHitbox& b = boxes[0];
    CHECK(b.name == "hit:blade");
    CHECK(b.zMin == doctest::Approx(4.0f + 8.0f)); // rows 10–15 above the foot row 23
    CHECK(b.zMax == doctest::Approx(4.0f + 14.0f));
    // Columns 9–16 are 0.5 to 7.5 pixels right of the pivot texel's centre: half a unit per
    // pixel along x and −y.
    CHECK(b.centre.x == doctest::Approx(10.0f + 2.0f));
    CHECK(b.centre.y == doctest::Approx(20.0f - 2.0f));
    // Mirrored, the blade is on the other side.
    const auto west = rpg::hitboxesOf(f, true, {10.0f, 20.0f, 4.0f}, 8.0f);
    REQUIRE(west.size() == 1);
    CHECK(west[0].centre.x == doctest::Approx(10.0f - 2.0f));
    CHECK(west[0].centre.y == doctest::Approx(20.0f + 2.0f));
    // The depth: 8 units along (1, 1)/√2 between corner 0 and corner 3.
    const glm::vec2 d = b.corners[3] - b.corners[0];
    CHECK(std::sqrt(d.x * d.x + d.y * d.y) == doctest::Approx(8.0f));
}

TEST_CASE("factions: same and allies are friendly, listed neutrals neutral, the rest hostile") {
    std::vector<rpg::FactionDef> defs(3);
    defs[0].id = "a";
    defs[0].allies = "b";
    defs[1].id = "b";
    defs[1].neutral = "c";
    defs[2].id = "c";
    const auto t = rpg::FactionTable::build(defs);
    REQUIRE(t);
    CHECK(t->relation("a", "a") == Relation::Friendly);
    CHECK(t->relation("a", "b") == Relation::Friendly);
    CHECK(t->relation("b", "a") == Relation::Friendly);
    CHECK(t->relation("c", "b") == Relation::Neutral);
    CHECK(t->relation("a", "c") == Relation::Hostile);
    CHECK(t->relation("", "") == Relation::Hostile);
    defs[2].allies = "nobody";
    std::vector<std::string> errors;
    CHECK_FALSE(rpg::FactionTable::build(defs, &errors));
    CHECK(errors == std::vector<std::string>{"c: nobody is not a faction"});
}

TEST_CASE("a swing hits each hostile target once, misses the ledge above and spares friends") {
    Arena arena;
    arena.target("bandit", 4.0f, -1.5f, 0.0f, "bandits");
    arena.target("wolf", 4.0f, 0.2f, 0.0f, nullptr); // no faction: hostile
    arena.target("high", 4.0f, -4.5f, 16.0f, "bandits"); // on the ledge: above the blade's 8–14
    arena.target("villager", 4.0f, 1.9f, 0.0f, "villagers");
    arena.target("deer", 4.0f, 3.6f, 0.0f, "wildlife"); // neutral to the player
    const entt::entity dummy = arena.target("dummy", 2.0f, 0.5f, 0.0f, "bandits");
    arena.scene.registry().get<rpg::Hurtbox>(dummy).enabled = false; // invulnerable
    arena.target("far", 30.0f, 0.0f, 0.0f, "bandits");
    arena.target("behind", -4.0f, 0.0f, 0.0f, "bandits"); // the blade is to the east
    arena.run(1);
    CHECK(arena.hits.empty()); // no swing open
    const auto& high = arena.scene.registry().get<scene::Transform>(arena.find("high"));
    CHECK(high.z == 16.0f); // it stands on the ledge

    rpg::beginSwing(arena.attacker());
    arena.run(10); // overlapping for ten steps: one hit each
    CHECK(arena.hits == std::vector<std::string>{"bandit#1", "wolf#1"});
    rpg::endSwing(arena.attacker());
    arena.run(5);
    CHECK(arena.hits.size() == 2);

    // The next swing may hit them again; friendly fire reaches allies and neutrals too.
    arena.attacker().friendlyFire = true;
    rpg::beginSwing(arena.attacker());
    arena.run(3);
    CHECK(arena.hits == std::vector<std::string>{"bandit#1", "wolf#1", "bandit#2", "wolf#2",
                                                 "villager#2", "deer#2"});
}

TEST_CASE("the animation's hitbox:on and hitbox:off frame events open and close the swing") {
    Arena arena;
    arena.target("bandit", 4.0f, 0.0f, 0.0f, "bandits");
    auto& a = arena.scene.registry().get<anim::Animator>(arena.hero);
    a.playing = true;
    arena.run(4);
    CHECK_FALSE(arena.attacker().swinging);
    arena.run(4); // past 100 ms: frame 1, hitbox:on
    CHECK(arena.attacker().swinging);
    arena.run(2);
    CHECK(arena.hits == std::vector<std::string>{"bandit#1"});
    arena.run(6); // past 200 ms: frame 2, hitbox:off
    CHECK_FALSE(arena.attacker().swinging);
    CHECK(arena.hits.size() == 1);
}

TEST_CASE("graph: interrupting an open swing closes it before the next collision query") {
    Arena arena;
    auto& reg = arena.scene.registry();
    reg.get<anim::Animator>(arena.hero).playing = true;
    std::string error;
    auto player = anim::GraphPlayer::create(*arena.sheet, {{"attack", "slash", anim::Direction::E}},
                                            {{"attack", "attack", "restart"}}, error);
    REQUIRE_MESSAGE(player.has_value(), error);
    auto& graph = reg.emplace<anim::GraphPlayer>(arena.hero, *player);
    arena.run(7);
    REQUIRE(arena.attacker().swinging);
    REQUIRE(graph.request("restart"));
    arena.run(1);
    REQUIRE(graph.entries() == 2);
    // The restarted clip has a blade slice, but its opening event is still five ticks away.
    arena.target("late", 4.f, 0.f, 0.f, "bandits");
    SUBCASE("the old marker cannot hit from a new state") {
        arena.run(2);
        CHECK_FALSE(arena.attacker().swinging);
        CHECK(arena.hits.empty());
        arena.run(5);
        CHECK(arena.hits == std::vector<std::string>{"late#2"});
    }
    SUBCASE("an independent manual swing survives") {
        rpg::beginSwing(arena.attacker());
        arena.run(1);
        CHECK(arena.attacker().swinging);
        CHECK(arena.hits == std::vector<std::string>{"late#2"});
    }
    SUBCASE("detaching the graph also releases the swing") {
        reg.remove<anim::GraphPlayer>(arena.hero);
        arena.run(1);
        CHECK_FALSE(arena.attacker().swinging);
        CHECK(arena.hits.empty());
    }
}

TEST_CASE("provoking one neutral actor permits a duel until the actor calms") {
    Arena arena;
    auto guard = arena.target("guard", 4.0f, 0.0f, 0.0f, "wildlife");
    auto other = arena.target("other", 4.0f, 2.0f, 0.0f, "wildlife");
    auto& reg = arena.scene.registry();
    reg.emplace<rpg::Provoked>(guard, arena.hero);
    CHECK(rpg::temporarilyHostile(reg, guard, arena.hero));
    CHECK_FALSE(rpg::temporarilyHostile(reg, other, arena.hero));
    CHECK_FALSE(rpg::temporarilyHostile(reg, guard, guard));
    rpg::beginSwing(arena.attacker());
    arena.run(2);
    rpg::endSwing(arena.attacker());
    REQUIRE(arena.hits.size() == 1);
    CHECK(arena.hits.front() == "guard#1");
    reg.remove<rpg::Provoked>(guard);
    rpg::beginSwing(arena.attacker());
    arena.run(2);
    CHECK(arena.hits.size() == 1);
    reg.destroy(guard);
    CHECK_FALSE(rpg::temporarilyHostile(reg, guard, arena.hero));
}
