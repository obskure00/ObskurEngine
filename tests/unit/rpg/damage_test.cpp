// The damage pipeline (roadmap M12.7): the formula's worked examples, crits, the minimum, and
// the feel of a hit in a scene: health, the Damaged event, a damage number, knockback, hitstop,
// flash, i-frames, stagger from broken poise, and death.

#include "rpg/combat/damage.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/camera_rig.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <limits>
#include <memory>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

using namespace obskur;

namespace {

rpg::StatDef stat(std::string id, double value, bool resource = false, bool death = false) {
    rpg::StatDef d;
    d.id = std::move(id);
    d.value = value;
    d.resource = resource;
    d.deathAtZero = death;
    return d;
}

std::shared_ptr<const rpg::StatSheet> sheet() {
    const std::vector<rpg::StatDef> defs{stat("hp", 40.0, true, true), stat("attack", 0.0),
                                         stat("defence", 0.0), stat("crit", 0.0),
                                         stat("resist_fire", 0.0)};
    auto s = rpg::StatSheet::build(defs);
    REQUIRE(s);
    return std::make_shared<const rpg::StatSheet>(std::move(*s));
}

rpg::DamageRules rules(rpg::DamageRulesDef def = {}) {
    std::string error;
    auto r = rpg::DamageRules::make(std::move(def), &error);
    REQUIRE_MESSAGE(r, error);
    return std::move(*r);
}

physics::Body small(float radius) {
    physics::Body b;
    b.radius = radius;
    return b;
}

rpg::Hit hit(entt::entity attacker, entt::entity target) {
    rpg::Hit h;
    h.attacker = attacker;
    h.target = target;
    return h;
}

} // namespace

TEST_CASE("damage: the worked examples of the default formula") {
    const auto s = sheet();
    rpg::StatBlock hero(s);
    rpg::StatBlock slime(s);
    hero.setBase("attack", 20.0);
    slime.setBase("defence", 5.0);
    slime.setBase("resist_fire", 0.25);
    const rpg::DamageRules r = rules();
    Rng rng(7);
    const Rng before = rng;

    // 20 × 150 / 100 × (1 − 0.25) − 5 = 22.5 − 5 = 17.5, rounded half up to 18.
    rpg::DamageResult d = r.compute(&hero, &slime, 150.0, "fire", rng);
    CHECK(d.raw == doctest::Approx(17.5));
    CHECK(d.amount == 18);
    CHECK_FALSE(d.critical);
    // Physical: no resist. 20 × 100 / 100 − 5 = 15.
    CHECK(r.compute(&hero, &slime, 100.0, "physical", rng).amount == 15);
    CHECK(rng == before); // without a crit chance, no random numbers are drawn

    // A sure crit: 17.5 × 1.5 = 26.25, rounded to 26.
    hero.setBase("crit", 1.0);
    d = r.compute(&hero, &slime, 150.0, "fire", rng);
    CHECK(d.critical);
    CHECK(d.amount == 26);
    CHECK(d.raw == doctest::Approx(17.5));
    hero.setBase("crit", 0.0);

    // Heavy armour: at least 1.
    slime.setBase("defence", 100.0);
    CHECK(r.compute(&hero, &slime, 100.0, "physical", rng).amount == 1);
    // No stats at all: attack 0, so the minimum.
    CHECK(r.compute(nullptr, nullptr, 100.0, "physical", rng).amount == 1);

    // A custom formula may scale with level.
    rpg::DamageRulesDef def;
    def.formula = "attack + 2 * (level - targetLevel)";
    hero.setLevel(5);
    slime.setLevel(2);
    CHECK(rules(def).compute(&hero, &slime, 100.0, "physical", rng).amount == 26);
    // Negative results clamp to 0.
    def.formula = "attack - 100";
    CHECK(rules(def).compute(&hero, &slime, 100.0, "physical", rng).amount == 0);
}

TEST_CASE("damage: the formula reads only the documented names") {
    rpg::DamageRulesDef def;
    def.formula = "attack * strength";
    std::string error;
    CHECK_FALSE(rpg::DamageRules::make(def, &error));
    CHECK(error.find("strength") != std::string::npos);
    def.formula = "attack +";
    CHECK_FALSE(rpg::DamageRules::make(def, &error));
    CHECK(error.rfind("formula", 0) == 0);
}

TEST_CASE("damage: a hit's feel in a scene, then death") {
    scene::Scene scene;
    rpg::addStatSystems(scene);
    rpg::DamageRulesDef def;
    def.poiseDamage = 20.0; // two hits break the default poise of 30
    rpg::CombatSystem combat(scene, rules(def));
    auto& reg = scene.registry();
    const auto s = sheet();

    const entt::entity hero = scene.spawn({100.0f, 100.0f, 0.0f});
    reg.emplace<physics::Body>(hero, small(1.0f));
    auto& heroStats = reg.emplace<rpg::Stats>(hero, rpg::Stats{rpg::StatBlock(s)});
    heroStats.block.setBase("attack", 15.0);
    reg.emplace<rpg::Attacker>(hero);

    const entt::entity slime = scene.spawn({110.0f, 100.0f, 0.0f});
    reg.emplace<physics::Body>(slime, small(1.0f));
    reg.emplace<rpg::Stats>(slime, rpg::Stats{rpg::StatBlock(s)});
    auto& hurt = reg.emplace<rpg::Hurtbox>(slime);
    hurt.iframes = 0.2f;
    reg.emplace<rpg::Poise>(slime);
    auto& sprite = reg.emplace<scene::Sprite>(slime);
    sprite.tint = {100, 200, 100, 255};

    std::vector<rpg::Damaged> damaged;
    struct Sink {
        std::vector<rpg::Damaged>* out;
        void on(const rpg::Damaged& d) { out->push_back(d); }
    } sink{&damaged};
    scene.events().sink<rpg::Damaged>().connect<&Sink::on>(sink);

    const float dt = 1.0f / 60.0f;
    const auto hp = [&] { return reg.get<rpg::Stats>(slime).block.current("hp"); };
    const auto numbers = [&] { return reg.view<rpg::DamageNumber>().size(); };

    scene.events().enqueue(hit(hero, slime));
    scene.step(dt);
    CHECK(hp() == doctest::Approx(25.0)); // 40 − 15
    REQUIRE(damaged.size() == 1);
    CHECK(damaged[0].breakdown.raw == doctest::Approx(15.0));
    CHECK(damaged[0].amount == 15);
    CHECK(damaged[0].element == "physical");
    CHECK(numbers() == 1);
    for (const auto [e, n] : reg.view<rpg::DamageNumber>().each()) CHECK(n.text == "15");
    // Frozen by hitstop, both of them; then pushed away (east, +x).
    CHECK(reg.all_of<rpg::Hitstop, scene::TimeScale>(slime));
    CHECK(reg.all_of<rpg::Hitstop>(hero));
    REQUIRE(reg.all_of<rpg::Knockback>(slime));
    CHECK(reg.get<rpg::Knockback>(slime).velocity.x > 80.0f);
    CHECK(reg.get<rpg::Knockback>(slime).velocity.y == doctest::Approx(0.0f));
    // Flashing white; invulnerable for its i-frames.
    CHECK(sprite.flash);
    CHECK(sprite.tint == glm::u8vec4{100, 200, 100, 255}); // renderer owns the white overlay
    CHECK(reg.all_of<rpg::Invulnerable>(slime));
    CHECK_FALSE(hurt.enabled);
    // 30 − 20, and a step of regeneration (15 per second).
    CHECK(reg.get<rpg::Poise>(slime).current == doctest::Approx(10.25f));
    CHECK_FALSE(reg.all_of<rpg::Stagger>(slime));

    const float x0 = reg.get<scene::Transform>(slime).x;
    for (int i = 0; i < 6; ++i) scene.step(dt); // 0.1 s: past hitstop and flash
    CHECK_FALSE(reg.all_of<rpg::Hitstop>(slime));
    CHECK_FALSE(reg.all_of<scene::TimeScale>(slime));
    CHECK_FALSE(sprite.flash);
    CHECK(sprite.tint == glm::u8vec4{100, 200, 100, 255});
    CHECK(reg.get<scene::Transform>(slime).x > x0 + 1.0f); // knocked back
    for (int i = 0; i < 12; ++i) scene.step(dt); // 0.3 s: i-frames over, knockback over
    CHECK_FALSE(reg.all_of<rpg::Invulnerable>(slime));
    CHECK(hurt.enabled);
    CHECK_FALSE(reg.all_of<rpg::Knockback>(slime));

    // The second hit breaks poise: staggered, poise back to full.
    scene.events().enqueue(hit(hero, slime));
    scene.step(dt);
    CHECK(hp() == doctest::Approx(10.0));
    CHECK(reg.all_of<rpg::Stagger>(slime));
    CHECK(reg.get<rpg::Poise>(slime).current == doctest::Approx(30.0f));

    // The third kills: Died from the stats system marks it Dead, its hurtbox off.
    for (int i = 0; i < 20; ++i) scene.step(dt);
    scene.events().enqueue(hit(hero, slime));
    for (int i = 0; i < 3; ++i) scene.step(dt);
    CHECK(hp() == doctest::Approx(0.0));
    CHECK(reg.all_of<rpg::Dead>(slime));
    CHECK_FALSE(hurt.enabled);
    CHECK(damaged.size() == 3);
    // Hits on the dead do nothing.
    scene.events().enqueue(hit(hero, slime));
    scene.step(dt);
    CHECK(damaged.size() == 3);

    // Numbers rise and expire after their life.
    for (int i = 0; i < 60; ++i) scene.step(dt);
    CHECK(numbers() == 0);
}

TEST_CASE("screen shake: whole pixels within its strength, fading to still, the same each time") {
    const auto run = [] {
        scene::CameraRig rig;
        rig.shake(3.0f, 0.2f);
        std::vector<glm::vec2> offsets;
        for (int i = 0; i < 15; ++i) {
            rig.stepShake(1.0f / 60.0f);
            offsets.push_back(rig.shakeOffset());
        }
        return offsets;
    };
    const std::vector<glm::vec2> a = run();
    CHECK(a == run());
    bool moved = false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        CHECK(a[i].x == std::round(a[i].x));
        CHECK(a[i].y == std::round(a[i].y));
        CHECK(std::abs(a[i].x) <= 3.0f);
        CHECK(std::abs(a[i].y) <= 3.0f);
        if (a[i] != glm::vec2{0.0f, 0.0f}) moved = true;
    }
    CHECK(moved);
    CHECK(a.back() == glm::vec2{0.0f, 0.0f}); // 0.25 s: over
}

TEST_CASE("damage: i-frames drop a second hit in the same step; hitstop restores a time scale") {
    scene::Scene scene;
    rpg::addStatSystems(scene);
    rpg::CombatSystem combat(scene, rules());
    auto& reg = scene.registry();
    const auto s = sheet();
    const entt::entity a = scene.spawn({100.0f, 100.0f, 0.0f});
    reg.emplace<rpg::Stats>(a, rpg::Stats{rpg::StatBlock(s)}).block.setBase("attack", 10.0);
    const entt::entity b = scene.spawn({100.0f, 100.0f, 0.0f});
    reg.emplace<rpg::Stats>(b, rpg::Stats{rpg::StatBlock(s)}).block.setBase("attack", 10.0);
    const entt::entity target = scene.spawn({110.0f, 100.0f, 0.0f});
    reg.emplace<rpg::Stats>(target, rpg::Stats{rpg::StatBlock(s)});
    reg.emplace<rpg::Hurtbox>(target).iframes = 0.5f;
    reg.emplace<scene::TimeScale>(target, scene::TimeScale{0.5f}); // slowed by something else

    scene.events().enqueue(hit(a, target));
    scene.events().enqueue(hit(b, target));
    scene.step(1.0f / 60.0f);
    CHECK(reg.get<rpg::Stats>(target).block.current("hp") == doctest::Approx(30.0)); // one hit
    CHECK(reg.get<scene::TimeScale>(target).scale == 0.0f);                           // frozen
    for (int i = 0; i < 6; ++i) scene.step(1.0f / 60.0f);
    CHECK_FALSE(reg.all_of<rpg::Hitstop>(target));
    REQUIRE(reg.all_of<scene::TimeScale>(target));
    CHECK(reg.get<scene::TimeScale>(target).scale == 0.5f); // its own scale again
    CHECK_FALSE(reg.all_of<scene::TimeScale>(a));          // the attackers had none
}

TEST_CASE("forecasts round each outcome before averaging without drawing gameplay random numbers") {
    rpg::DamageRulesDef def;
    def.formula = "power";
    auto rule = rules(def);
    rpg::StatBlock actor(sheet());
    actor.setBase("crit", 0.25);
    auto prediction = rule.forecast(&actor, nullptr, 1.5, "ice");
    CHECK(prediction.normal.amount == 2);
    CHECK(prediction.criticalAmount == 2);
    CHECK(prediction.mean() == 2);
    actor.setBase("crit", 2);
    prediction = rule.forecast(&actor, nullptr, 3, "ice");
    CHECK(prediction.criticalChance == 1);
    CHECK(prediction.mean() == 5);
    obskur::Rng rng(123);
    auto other = rng;
    CHECK(rule.compute(&actor, nullptr, 3, "ice", rng).amount == 5);
    (void)other.nextDouble();
    CHECK(rng == other);
    CHECK(rule.compute(nullptr, nullptr, -30, "ice", rng).amount == 0);
    CHECK(rng == other);
    CHECK(rule.compute(nullptr, nullptr, 1e50, "ice", rng).amount ==
          std::numeric_limits<int>::max());
}
