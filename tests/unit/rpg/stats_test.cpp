#include "rpg/stats/formula.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/assets/vfs.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace {

using obskur::rpg::Formula;
using obskur::rpg::Modifier;
using obskur::rpg::ModifierKind;
using obskur::rpg::StatBlock;
using obskur::rpg::StatDef;
using obskur::rpg::StatSheet;

StatDef def(std::string id, double base, std::string formula = {}, bool resource = false,
            bool death = false, double lo = 0.0, double hi = 1.0e9) {
    StatDef d;
    d.id = std::move(id);
    d.value = base;
    d.formula = std::move(formula);
    d.resource = resource;
    d.deathAtZero = death;
    d.min = lo;
    d.max = hi;
    return d;
}

Modifier mod(std::string stat, ModifierKind kind, double value, std::string source,
             double duration = -1.0) {
    return Modifier{.stat = std::move(stat),
                    .kind = kind,
                    .value = value,
                    .source = std::move(source),
                    .duration = duration};
}

obskur::rpg::LevelCurve curve(std::string id, std::string xp, int maxLevel = 99) {
    return obskur::rpg::LevelCurve{.id = std::move(id), .xp = std::move(xp), .maxLevel = maxLevel};
}

double eval(const char* text, std::vector<double> values = {}) {
    std::string error;
    const auto f = Formula::compile(text, &error);
    REQUIRE_MESSAGE(f.has_value(), error);
    return f->evaluate(values);
}

std::string compileError(const char* text) {
    std::string error;
    CHECK_FALSE(Formula::compile(text, &error).has_value());
    return error;
}

std::shared_ptr<const StatSheet> sheet() {
    std::vector<StatDef> defs = {
        def("vit", 4),
        def("str", 3),
        def("maxHp", 0, "20 + 5 * vit + 2 * level", true, true),
        def("attack", 0, "str * 2 + floor(maxHp / 10)"),
        def("speed", 60, {}, false, false, 10, 120),
        def("mana", 10, {}, true),
    };
    std::vector<std::string> errors;
    auto s = StatSheet::build(defs, &errors);
    REQUIRE_MESSAGE(s.has_value(), (errors.empty() ? std::string() : errors.front()));
    return std::make_shared<const StatSheet>(std::move(*s));
}

} // namespace

TEST_CASE("formulas: precedence, functions and deterministic powers") {
    CHECK(eval("1 + 2 * 3") == 7.0);
    CHECK(eval("(1 + 2) * 3") == 9.0);
    CHECK(eval("2 ^ 3 ^ 2") == 512.0); // right-associative
    CHECK(eval("-2 ^ 2") == -4.0);     // unary minus binds looser than ^
    CHECK(eval("10 / 4") == 2.5);
    CHECK(eval("7 / 0") == 0.0);
    CHECK(eval("max(1, floor(3.7)) + min(2, ceil(0.2)) + abs(-1) + round(2.5)") == 8.0);
    CHECK(eval("clamp(15, 0, 10)") == 10.0);
    CHECK(eval("100 * level ^ 1.5", {4.0}) == doctest::Approx(800.0));
    CHECK(eval("2 ^ -2") == 0.25);

    const auto f = Formula::compile("20 + 5 * vit + 2 * level + vit");
    REQUIRE(f);
    CHECK(f->names() == std::vector<std::string>{"vit", "level"});
    CHECK(f->evaluate({4.0, 3.0}) == 50.0);
    CHECK(Formula::compile("12.5")->isConstant());

    CHECK(compileError("1 +") == "column 4: a value is missing");
    CHECK(compileError("(1 + 2") == "column 7: ')' is missing");
    CHECK(compileError("sqrt(4)") == "column 1: no function sqrt");
    CHECK(compileError("min(1)") == "column 1: min takes 2 arguments");
    CHECK(compileError("2 $ 3") == "column 3: unexpected '$'");
    CHECK(compileError("1.2.3") == "column 1: 1.2.3 is not a number");
}

TEST_CASE("stat sheets order formulas and reject unknown names and loops") {
    const auto s = sheet();
    CHECK(s->size() == 6);
    CHECK(s->index("attack") == 3);
    CHECK(s->index("nope") == StatSheet::kNone);

    std::vector<std::string> errors;
    std::vector<StatDef> bad = {def("a", 0, "b + 1"), def("b", 0, "a * 2"), def("c", 0, "luck"),
                                def("c", 0), def("d", 0, "1 +")};
    CHECK_FALSE(StatSheet::build(bad, &errors));
    CHECK(errors == std::vector<std::string>{"c: defined twice",
                                             "d: formula column 4: a value is missing",
                                             "c: formula reads luck, which is not a stat",
                                             "a: its formula reads itself through other stats"});
}

TEST_CASE("stat values: formulas, modifier order, clamping and sources") {
    StatBlock b(sheet());
    CHECK(b.get("maxHp") == 42.0); // 20 + 5 * 4 + 2 * 1
    CHECK(b.get("attack") == 10.0); // 3 * 2 + floor(4.2)

    // (base + flat) × (1 + Σ%) × Π mul, whatever order they were added in.
    const auto ring = b.addModifier(mod("str", ModifierKind::Multiply, 2.0, "item:ring"));
    b.addModifier(mod("str", ModifierKind::AddPercent, 0.5, "status:rage"));
    b.addModifier(mod("str", ModifierKind::Flat, 1.0, "item:sword"));
    b.addModifier(mod("str", ModifierKind::AddPercent, 0.25, "status:rage"));
    CHECK(b.get("str") == (3.0 + 1.0) * (1.0 + 0.75) * 2.0);
    CHECK(b.get("attack") == 14.0 * 2.0 + 4.0);
    CHECK(b.removeSource("status:rage") == 2);
    CHECK(b.get("str") == 8.0);
    CHECK(b.removeModifier(ring));
    CHECK_FALSE(b.removeModifier(ring));
    CHECK(b.get("str") == 4.0);
    CHECK(b.addModifier(mod("luck", ModifierKind::Flat, 1.0, "x")) == 0);

    // min and max bound the result.
    b.addModifier(mod("speed", ModifierKind::Multiply, 3.0, "haste"));
    CHECK(b.get("speed") == 120.0);
    b.removeSource("haste");
    b.addModifier(mod("speed", ModifierKind::Flat, -100.0, "mud"));
    CHECK(b.get("speed") == 10.0);
}

TEST_CASE("stat values are cached and only the touched chain is computed again") {
    StatBlock b(sheet());
    for (const char* s : {"vit", "str", "maxHp", "attack", "speed", "mana"}) (void)b.get(s);
    const auto before = b.computations();
    for (int i = 0; i < 10; ++i) {
        (void)b.get("attack");
        (void)b.get("maxHp");
    }
    CHECK(b.computations() == before); // all cached

    b.addModifier(mod("speed", ModifierKind::Flat, 5.0, "boots"));
    (void)b.get("attack");
    CHECK(b.computations() == before); // speed is not in attack's chain
    (void)b.get("speed");
    CHECK(b.computations() == before + 1);

    b.setBase("vit", 6.0); // vit → maxHp → attack
    const auto mid = b.computations();
    CHECK(b.get("attack") == 6.0 + 5.0);
    CHECK(b.computations() <= mid + 3);
    (void)b.get("attack");
    (void)b.get("str");
    CHECK(b.computations() <= mid + 3);
}

TEST_CASE("timed modifiers expire with ticks") {
    StatBlock b(sheet());
    b.addModifier(mod("str", ModifierKind::Flat, 10.0, "potion", 1.0));
    b.addModifier(mod("str", ModifierKind::Flat, 1.0, "ring"));
    CHECK(b.get("str") == 14.0);
    for (int i = 0; i < 59; ++i) b.tick(1.0 / 60.0);
    CHECK(b.get("str") == 14.0);
    b.tick(1.0 / 60.0);
    CHECK(b.get("str") == 4.0);
    CHECK(b.modifierCount() == 1);
}

TEST_CASE("resources keep a current value and report death once") {
    StatBlock b(sheet());
    int deaths = 0;
    b.onDepleted = [&](std::string_view stat) {
        CHECK(stat == "maxHp");
        ++deaths;
    };
    CHECK(b.current("maxHp") == 42.0);
    CHECK(b.damage("maxHp", 10.0) == 10.0);
    CHECK(b.current("maxHp") == 32.0);
    CHECK(b.heal("maxHp", 50.0) == 10.0);
    // A lower max clamps the current value; a higher one does not refill it.
    b.addModifier(mod("maxHp", ModifierKind::Flat, -30.0, "curse"));
    CHECK(b.current("maxHp") == 12.0);
    b.removeSource("curse");
    CHECK(b.current("maxHp") == 12.0);
    CHECK(b.damage("maxHp", 100.0) == 12.0);
    CHECK(b.damage("maxHp", 5.0) == 0.0);
    CHECK(deaths == 1);
    CHECK(b.takeDepleted() == std::vector<std::string>{"maxHp"});
    CHECK(b.takeDepleted().empty());
    // Mana is a resource without death.
    b.damage("mana", 10.0);
    CHECK(b.current("mana") == 0.0);
    CHECK(deaths == 1);
    CHECK(b.takeDepleted().empty());
    // Revived, it can die again.
    b.heal("maxHp", 1.0);
    b.damage("maxHp", 1.0);
    CHECK(deaths == 2);
}

TEST_CASE("experience levels up along the curve with class growth") {
    StatBlock b(sheet());
    std::string error;
    const auto p = obskur::rpg::Progression::make(curve("standard", "100 * (level - 1) ^ 2", 4),
                                                  "vit 2, str=1.5", &error);
    REQUIRE_MESSAGE(p.has_value(), error);
    CHECK(p->toReach(2) == 100);
    CHECK(p->toReach(3) == 400);
    CHECK(b.addExperience(99, *p) == 0);
    CHECK(b.level() == 1);
    CHECK(b.addExperience(1, *p) == 1);
    CHECK(b.level() == 2);
    CHECK(b.base("vit") == 6.0);
    CHECK(b.base("str") == 4.5);
    CHECK(b.get("maxHp") == 20.0 + 30.0 + 4.0); // level and vit both in the formula
    // Enough for two levels at once; the cap stops at 4 and drops the rest.
    CHECK(b.addExperience(400 + 900 + 5000, *p) == 2);
    CHECK(b.level() == 4);
    CHECK(b.experience() == 0);
    CHECK(b.base("vit") == 10.0);

    CHECK_FALSE(obskur::rpg::Progression::make(curve("bad", "luck * 2"), {}, &error));
    CHECK(error == "bad: xp reads luck; only level");
    CHECK_FALSE(obskur::rpg::Progression::make(curve("c", "100 * level"), "vit", &error));
}

TEST_CASE("stat, level and class records load, and the Stats system emits Died") {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_tests" / "stat_records";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "data" / "stats");
    std::filesystem::create_directories(dir / "data" / "levels");
    std::filesystem::create_directories(dir / "data" / "classes");
    std::ofstream(dir / "data" / "stats" / "core.json") << R"({
      "vit": {"value": 5},
      "hp": {"formula": "10 * vit", "resource": true, "deathAtZero": true}
    })";
    std::ofstream(dir / "data" / "levels" / "curves.json")
        << R"({"fast": {"xp": "50 * level", "maxLevel": 10}})";
    std::ofstream(dir / "data" / "classes" / "classes.json")
        << R"({"knight": {"name": "class.knight", "curve": "fast", "growth": "vit 1"}})";
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(dir));
    obskur::data::Records records;
    obskur::rpg::registerStatRecords(records);
    CHECK(records.load(vfs).empty());
    auto s = StatSheet::fromRecords(records);
    REQUIRE(s);
    const auto knight = obskur::rpg::Progression::fromClass(records, "knight");
    REQUIRE(knight);

    obskur::scene::Scene scene;
    obskur::rpg::addStatSystems(scene);
    const entt::entity hero = scene.spawn({0.0f, 0.0f, 0.0f});
    auto& stats = scene.registry().emplace<obskur::rpg::Stats>(
        hero, obskur::rpg::Stats{StatBlock(std::make_shared<const StatSheet>(std::move(*s)))});
    CHECK(stats.block.get("hp") == 50.0);
    CHECK(stats.block.addExperience(100, *knight) == 1);
    CHECK(stats.block.get("hp") == 60.0);

    std::vector<std::string> died;
    struct Sink {
        std::vector<std::string>* out;
        void on(const obskur::rpg::Died& d) { out->push_back(d.stat); }
    } sink{&died};
    scene.events().sink<obskur::rpg::Died>().connect<&Sink::on>(sink);
    scene.registry().get<obskur::rpg::Stats>(hero).block.damage("hp", 500.0);
    scene.step(1.0f / 60.0f);
    CHECK(died == std::vector<std::string>{"hp"});
}

TEST_CASE("experience counts real levels and preserves the remainder across signed limits") {
    obskur::rpg::Progression progression;
    StatBlock empty;
    CHECK(empty.addExperience(200, progression) == 0);
    CHECK(empty.level() == 1);
    CHECK(empty.experience() == 0);

    const auto maximum = std::numeric_limits<std::int64_t>::max();
    progression.maxLevel = 3;
    progression.xp = Formula::constant(1e24);
    REQUIRE(progression.toReach(2) == maximum);
    StatBlock b(sheet());
    b.restoreExperience(maximum - 5);
    CHECK(b.addExperience(0, progression) == 0);
    CHECK(b.addExperience(-1, progression) == 0);
    CHECK(b.experience() == maximum - 5);
    CHECK(b.addExperience(10, progression) == 1);
    CHECK(b.level() == 2);
    CHECK(b.experience() == 5);
    CHECK(b.addExperience(maximum, progression) == 1);
    CHECK(b.level() == 3);
    CHECK(b.experience() == 0);
    progression.xp = Formula::constant(-1e24);
    CHECK(progression.toReach(2) == 1);
    progression.xp = Formula::constant(1.5);
    CHECK(progression.toReach(2) == 2);
}

TEST_CASE("class growth must be finite") {
    for (const auto* growth : {"hp inf", "hp nan", "hp 1e500"}) {
        std::string error;
        CHECK_FALSE(obskur::rpg::Progression::make(curve("standard", "100"), growth, &error));
        CHECK_FALSE(error.empty());
    }
    CHECK(obskur::rpg::Progression::make(curve("standard", "100"), "hp -1.5"));
}
