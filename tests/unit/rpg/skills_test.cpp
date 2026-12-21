#include "rpg/stats/skills.hpp"

#include <doctest/doctest.h>

#include <limits>
#include <ostream>

namespace {
using namespace obskur::rpg;

std::shared_ptr<StatSheet> skillStats() {
    StatDef attack, damage, health;
    attack.id = "attack";
    attack.value = 4;
    damage.id = "damage";
    damage.formula = "attack * 2";
    health.id = "hp";
    health.value = 20;
    health.resource = true;
    return std::make_shared<StatSheet>(
        StatSheet::build(std::vector<StatDef>{attack, damage, health}).value());
}

const std::vector<SkillDef> skills{
    {"mastery", "attack", 3, 2, "aim vigor"},
    {"aim", "attack", 2, 1, ""},
    {"vigor", "hp", 5, 1, ""},
};

TEST_CASE("skills validate every branch including isolated cycles before play") {
    auto sheet = skillStats();
    auto reject = [&](std::vector<SkillDef> defs, std::string_view reason) {
        std::string error;
        CHECK_FALSE(SkillTree::build(defs, *sheet, error));
        CHECK_MESSAGE(error.find(reason) != std::string::npos, error);
    };
    reject({}, "at least one");
    reject({skills[1], skills[1]}, "duplicate skill");
    reject({skills[0]}, "unknown prerequisite");
    reject({skills[1], {"a", "attack", 1, 1, "b"}, {"b", "attack", 1, 1, "a"}}, "cycle");
    reject({skills[1], {"a", "attack", 1, 1, "aim aim"}}, "duplicate prerequisite");
    for (const auto* id : {"", "two words"}) reject({{id, "hp", 1, 1, ""}}, "invalid skill ID");
    reject({{"a", "missing", 1, 1, ""}}, "unknown stat");
    for (double bad : {0.0, -1.0, std::numeric_limits<double>::infinity(),
                       std::numeric_limits<double>::quiet_NaN()}) {
        reject({{"a", "hp", bad, 1, ""}}, "bonus");
        reject({{"a", "hp", 1, bad, ""}}, "cost");
    }
    reject({{"a", "hp", 1, 2.5, ""}}, "cost");
    reject({{"a", "hp", 1, 1e12, ""}}, "cost");
}

TEST_CASE("skills spend earned levels once and refund only leaf bonuses") {
    std::string error;
    auto sheet = skillStats();
    auto tree = SkillTree::build(skills, *sheet, error);
    REQUIRE_MESSAGE(tree, error);
    StatBlock actor(sheet);
    actor.addModifier({"attack", ModifierKind::Flat, 3, "item:blade", -1});
    actor.addModifier({"attack", ModifierKind::Flat, 1, "status:rage", 5});
    CHECK(tree->available(actor).value() == 0);
    CHECK(tree->learn(actor, "aim") == SkillResult::InsufficientPoints);
    CHECK(tree->learn(actor, "missing") == SkillResult::Unknown);
    CHECK(tree->refund(actor, "missing") == SkillResult::Unknown);
    CHECK(tree->find("missing") == nullptr);
    REQUIRE(actor.addExperience(300, Progression{}) == 3);
    CHECK(tree->learn(actor, "aim") == SkillResult::Changed);
    CHECK(tree->learned(actor, "aim"));
    CHECK(tree->learn(actor, "aim") == SkillResult::AlreadyLearned);
    CHECK(tree->learn(actor, "mastery") == SkillResult::MissingPrerequisite);
    CHECK(tree->learn(actor, "vigor") == SkillResult::Changed);
    CHECK(actor.current("hp") == 20);
    actor.heal("hp", 5);
    CHECK(actor.current("hp") == 25);
    CHECK(tree->learn(actor, "mastery") == SkillResult::InsufficientPoints);
    CHECK(tree->available(actor).value() == 1);
    REQUIRE(actor.addExperience(100, Progression{}) == 1);
    CHECK(tree->learn(actor, "mastery") == SkillResult::Changed);
    CHECK(tree->available(actor).value() == 0);
    CHECK(tree->refund(actor, "aim") == SkillResult::Required);
    CHECK(tree->refund(actor, "vigor") == SkillResult::Required);
    CHECK(actor.get("damage") == 26);
    CHECK(tree->refund(actor, "mastery") == SkillResult::Changed);
    CHECK(tree->refund(actor, "mastery") == SkillResult::NotLearned);
    CHECK(tree->refund(actor, "vigor") == SkillResult::Changed);
    CHECK(actor.current("hp") == 20);
    CHECK(tree->refund(actor, "aim") == SkillResult::Changed);
    CHECK_FALSE(tree->learned(actor, "aim"));
    CHECK(tree->available(actor).value() == 4);
    CHECK(actor.base("attack") == 4);
    CHECK(actor.get("damage") == 16);
    actor.tick(6);
    CHECK(actor.get("damage") == 14);
}

TEST_CASE("skills restore atomically in any order and reject inconsistent active grants") {
    std::string error;
    auto sheet = skillStats();
    auto tree = SkillTree::build(skills, *sheet, error).value();
    StatBlock actor(sheet);
    using Ids = std::vector<std::string>;
    const Ids full{"mastery", "vigor", "aim"};
    actor.setLevel(4);
    for (const auto& ids :
         {full, Ids{"aim", "aim"}, Ids{"vigor", "missing"}, Ids{"mastery", "aim"}}) {
        CHECK_FALSE(tree.restore(actor, ids));
        CHECK(actor.modifierCount() == 0);
    }
    actor.setLevel(5);
    CHECK(tree.restore(actor, {}));
    REQUIRE(tree.restore(actor, full));
    CHECK_FALSE(tree.restore(actor, full));
    CHECK(actor.modifierCount() == 3);
    CHECK(actor.get("attack") == 9);
    actor.setLevel(4);
    CHECK_FALSE(tree.available(actor));
    actor.setLevel(5);
    for (const auto& extra :
         std::vector<Modifier>{{"attack", ModifierKind::Flat, 2, "modules.skills/aim", -1},
                               {"attack", ModifierKind::Flat, 1, "modules.skills/bad", -1}}) {
        auto id = actor.addModifier(extra);
        CHECK_FALSE(tree.available(actor));
        CHECK(tree.learn(actor, "aim") == SkillResult::InvalidState);
        CHECK(tree.refund(actor, "aim") == SkillResult::InvalidState);
        actor.removeModifier(id);
    }
    StatBlock blank;
    CHECK_FALSE(tree.available(blank));
    CHECK(tree.learn(blank, "aim") == SkillResult::InvalidState);
    actor.setLevel(std::numeric_limits<int>::lowest());
    CHECK_FALSE(tree.available(actor));
}
} // namespace
