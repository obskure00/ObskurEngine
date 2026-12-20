#include "rpg/stats/stats.hpp"
#include "rpg/stats/status.hpp"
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

using obskur::rpg::ApplyResult;
using obskur::rpg::Stacking;
using obskur::rpg::StatBlock;
using obskur::rpg::StatDef;
using obskur::rpg::StatSheet;
using obskur::rpg::StatusEffectDef;
using obskur::rpg::StatusEffects;
using obskur::rpg::StatusLibrary;

StatDef stat(std::string id, double value, bool resource = false, bool death = false) {
    StatDef d;
    d.id = std::move(id);
    d.value = value;
    d.resource = resource;
    d.deathAtZero = death;
    return d;
}

StatusEffectDef effect(std::string id, double duration, Stacking stacking = Stacking::Refresh,
                       int maxStacks = 1) {
    StatusEffectDef d;
    d.id = std::move(id);
    d.duration = duration;
    d.stacking = stacking;
    d.maxStacks = maxStacks;
    return d;
}

struct Actor {
    std::shared_ptr<const StatSheet> sheet;
    std::shared_ptr<const StatusLibrary> library;
    StatBlock stats;
    StatusEffects effects;

    explicit Actor(std::vector<StatusEffectDef> defs) {
        const std::vector<StatDef> stats_ = {stat("hp", 100, true, true), stat("mp", 20, true),
                                             stat("speed", 60), stat("attack", 10)};
        auto s = StatSheet::build(stats_);
        REQUIRE(s);
        sheet = std::make_shared<const StatSheet>(std::move(*s));
        std::vector<std::string> errors;
        auto lib = StatusLibrary::build(defs, *sheet, &errors);
        REQUIRE_MESSAGE(lib, (errors.empty() ? std::string() : errors.front()));
        library = std::make_shared<const StatusLibrary>(std::move(*lib));
        stats = StatBlock(sheet);
        effects = StatusEffects(library);
    }

    void run(double seconds) {
        const int steps = static_cast<int>(seconds * 60.0 + 0.5);
        for (int i = 0; i < steps; ++i) effects.tick(stats, 1.0 / 60.0);
    }
};

} // namespace

TEST_CASE("status stacking: refresh restarts the duration") {
    auto haste = effect("haste", 4.0);
    haste.modifiers = "speed *1.5, attack +10%";
    Actor a({haste});
    CHECK(a.effects.apply(a.stats, "haste") == ApplyResult::Applied);
    CHECK(a.stats.get("speed") == 90.0);
    CHECK(a.stats.get("attack") == doctest::Approx(11.0));
    a.run(3.0);
    CHECK(a.effects.apply(a.stats, "haste") == ApplyResult::Refreshed);
    CHECK(a.effects.remaining("haste") == doctest::Approx(4.0));
    CHECK(a.stats.get("speed") == 90.0); // modifiers once, not twice
    a.run(3.0);
    CHECK(a.effects.has("haste"));
    a.run(1.0);
    CHECK_FALSE(a.effects.has("haste"));
    CHECK(a.stats.get("speed") == 60.0);
    CHECK(a.effects.takeEnded() == std::vector<std::string>{"haste"});
}

TEST_CASE("status stacking: stack adds up to the max, then refreshes") {
    auto rage = effect("rage", 5.0, Stacking::Stack, 3);
    rage.modifiers = "attack +2";
    Actor a({rage});
    CHECK(a.effects.apply(a.stats, "rage") == ApplyResult::Applied);
    CHECK(a.effects.apply(a.stats, "rage") == ApplyResult::Stacked);
    CHECK(a.effects.apply(a.stats, "rage") == ApplyResult::Stacked);
    CHECK(a.effects.stacks("rage") == 3);
    CHECK(a.stats.get("attack") == 16.0);
    a.run(2.0);
    CHECK(a.effects.apply(a.stats, "rage") == ApplyResult::Refreshed);
    CHECK(a.effects.stacks("rage") == 3);
    CHECK(a.stats.get("attack") == 16.0);
    CHECK(a.effects.remaining("rage") == doctest::Approx(5.0));
    CHECK(a.effects.remove(a.stats, "rage"));
    CHECK(a.stats.get("attack") == 10.0);
    CHECK(a.effects.takeEnded().empty()); // removed by hand, not ended
}

TEST_CASE("status stacking: ignore keeps the first application") {
    auto stun = effect("stun", 2.0, Stacking::Ignore);
    stun.flags = "stunned, rooted";
    Actor a({stun});
    CHECK(a.effects.apply(a.stats, "stun") == ApplyResult::Applied);
    a.run(1.5);
    CHECK(a.effects.apply(a.stats, "stun") == ApplyResult::Ignored);
    CHECK(a.effects.hasFlag("stunned"));
    CHECK(a.effects.hasFlag("rooted"));
    CHECK_FALSE(a.effects.hasFlag("silenced"));
    a.run(0.5);
    CHECK_FALSE(a.effects.hasFlag("stunned"));
    CHECK(a.effects.apply(a.stats, "nothing") == ApplyResult::Unknown);
}

TEST_CASE("damage and healing over time tick per interval and per stack") {
    auto poison = effect("poison", 3.0, Stacking::Stack, 5);
    poison.tickStat = "hp";
    poison.tickAmount = -2.0;
    auto regen = effect("regen", 0.0); // until removed
    regen.tickStat = "mp";
    regen.tickAmount = 1.0;
    regen.tickInterval = 0.5;
    Actor a({poison, regen});
    a.effects.apply(a.stats, "poison");
    a.run(0.99);
    CHECK(a.stats.current("hp") == 100.0);
    a.run(0.01 + 1.0 / 120.0); // past 1 s
    CHECK(a.stats.current("hp") == 98.0);
    a.effects.apply(a.stats, "poison"); // 2 stacks, 3 s again; the tick timer keeps its phase
    a.run(3.0);
    // Ticks at 2, 3, 4 s at 2 stacks; the duration restarted at ~1 s.
    CHECK(a.stats.current("hp") == 98.0 - 3 * 4.0);
    CHECK_FALSE(a.effects.has("poison"));

    a.stats.damage("mp", 10.0);
    a.effects.apply(a.stats, "regen");
    a.run(2.0);
    CHECK(a.stats.current("mp") == 14.0);
    a.run(100.0);
    CHECK(a.stats.current("mp") == 20.0); // healing stops at the max
    CHECK(a.effects.has("regen"));
    CHECK(a.effects.remaining("regen") < 0.0);

    // Damage over time can kill.
    auto doom = effect("doom", 1.0);
    doom.tickStat = "hp";
    doom.tickAmount = -1000.0;
    Actor b({doom});
    b.effects.apply(b.stats, "doom");
    b.run(1.0);
    CHECK(b.stats.current("hp") == 0.0);
    CHECK(b.stats.takeDepleted() == std::vector<std::string>{"hp"});
}

TEST_CASE("immunity: permanent, granted by an effect, and by tag") {
    auto poison = effect("poison", 5.0);
    poison.tags = "poison, toxic";
    auto venom = effect("venom", 5.0);
    venom.tags = "toxic";
    auto ward = effect("ward", 10.0);
    ward.immunities = "toxic";
    auto stun = effect("stun", 1.0);
    Actor a({poison, venom, ward, stun});

    a.effects.addImmunity("stun");
    CHECK(a.effects.apply(a.stats, "stun") == ApplyResult::Immune);
    CHECK(a.effects.removeImmunity("stun"));
    CHECK(a.effects.apply(a.stats, "stun") == ApplyResult::Applied);

    CHECK(a.effects.apply(a.stats, "poison") == ApplyResult::Applied);
    CHECK(a.effects.apply(a.stats, "venom") == ApplyResult::Applied);
    // The ward cleanses what it blocks, then blocks it.
    CHECK(a.effects.apply(a.stats, "ward") == ApplyResult::Applied);
    CHECK_FALSE(a.effects.has("poison"));
    CHECK_FALSE(a.effects.has("venom"));
    CHECK(a.effects.has("stun"));
    CHECK(a.effects.apply(a.stats, "venom") == ApplyResult::Immune);
    CHECK(a.effects.isImmune("poison"));
    a.run(10.0);
    CHECK_FALSE(a.effects.isImmune("poison"));
    CHECK(a.effects.apply(a.stats, "poison") == ApplyResult::Applied);
    CHECK(a.effects.removeTagged(a.stats, "toxic") == 1);
}

TEST_CASE("status visuals combine tints and list emitters and icons") {
    auto burn = effect("burn", 5.0);
    burn.tint = {255, 128, 128, 255};
    burn.emitter = "fx/flames";
    burn.icon = "ui/burn";
    auto frozen = effect("frozen", 5.0);
    frozen.tint = {128, 128, 255, 255};
    frozen.palette = "pal/ice";
    frozen.icon = "ui/frozen";
    Actor a({burn, frozen});
    CHECK(a.effects.visuals().tint == glm::u8vec4(255, 255, 255, 255));
    a.effects.apply(a.stats, "burn");
    a.effects.apply(a.stats, "frozen");
    const auto v = a.effects.visuals();
    CHECK(v.tint == glm::u8vec4(128, 64, 128, 255));
    CHECK(v.palette == "pal/ice");
    CHECK(v.emitters == std::vector<std::string>{"fx/flames"});
    CHECK(v.icons == std::vector<std::string>{"ui/burn", "ui/frozen"});
}

TEST_CASE("status libraries reject bad modifiers, stats and intervals") {
    const std::vector<StatDef> stats = {stat("hp", 10, true), stat("speed", 5)};
    const auto sheet = StatSheet::build(stats);
    REQUIRE(sheet);
    auto a = effect("a", 1.0);
    a.modifiers = "speed *2, luck +1";
    auto b = effect("b", 1.0);
    b.modifiers = "speed 2";
    auto c = effect("c", 1.0);
    c.tickStat = "speed";
    c.tickInterval = 0.0;
    auto d = effect("d", 1.0);
    d.modifiers = "speed *10%";
    std::vector<std::string> errors;
    CHECK_FALSE(StatusLibrary::build(std::vector<StatusEffectDef>{a, b, c, d, a}, *sheet, &errors));
    CHECK(errors == std::vector<std::string>{
                        "a: modifies luck, which is not a stat",
                        "b: modifiers column 7: speed needs +N, -N, +N% or *N",
                        "c: ticks speed, which is not a resource",
                        "c: tickInterval must be above 0",
                        "d: modifiers column 7: *N takes no %",
                        "a: defined twice",
                    });
    CHECK(obskur::rpg::splitList(" a,b  c ,") == std::vector<std::string>{"a", "b", "c"});
}

TEST_CASE("status records load and the status system ends effects and kills") {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_tests" / "status_records";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "data" / "stats");
    std::filesystem::create_directories(dir / "data" / "statuses");
    std::ofstream(dir / "data" / "stats" / "core.json")
        << R"({"hp": {"value": 10, "resource": true, "deathAtZero": true}, "speed": {"value": 4}})";
    std::ofstream(dir / "data" / "statuses" / "effects.json") << R"({
      "poison": {"duration": 2, "tickStat": "hp", "tickAmount": -6, "stacking": "stack",
                 "maxStacks": 3, "tint": "#80ff80"},
      "slow": {"duration": 0.5, "modifiers": "speed -50%", "stacking": "ignore"}
    })";
    obskur::assets::Vfs vfs;
    REQUIRE(vfs.mount(dir));
    obskur::data::Records records;
    obskur::rpg::registerStatRecords(records);
    obskur::rpg::registerStatusRecords(records);
    CHECK(records.load(vfs).empty());
    auto sheet = StatSheet::fromRecords(records);
    REQUIRE(sheet);
    auto sharedSheet = std::make_shared<const StatSheet>(std::move(*sheet));
    auto lib = StatusLibrary::fromRecords(records, *sharedSheet);
    REQUIRE(lib);
    REQUIRE(lib->find("poison"));
    CHECK(lib->find("poison")->def.stacking == Stacking::Stack);
    CHECK(lib->find("poison")->def.tint == glm::u8vec4(128, 255, 128, 255));

    obskur::scene::Scene scene;
    obskur::rpg::addStatusSystems(scene);
    obskur::rpg::addStatSystems(scene);
    const entt::entity e = scene.spawn({0.0f, 0.0f, 0.0f});
    auto& reg = scene.registry();
    reg.emplace<obskur::rpg::Stats>(e, obskur::rpg::Stats{StatBlock(sharedSheet)});
    reg.emplace<obskur::rpg::Statuses>(
        e, obskur::rpg::Statuses{
               StatusEffects(std::make_shared<const StatusLibrary>(std::move(*lib)))});
    auto& stats = reg.get<obskur::rpg::Stats>(e).block;
    auto& fx = reg.get<obskur::rpg::Statuses>(e).effects;
    fx.apply(stats, "slow");
    CHECK(stats.get("speed") == 2.0);

    std::vector<std::string> log;
    struct Sink {
        std::vector<std::string>* out;
        void ended(const obskur::rpg::StatusEnded& s) { out->push_back("ended " + s.effect); }
        void died(const obskur::rpg::Died& d) { out->push_back("died " + d.stat); }
    } sink{&log};
    scene.events().sink<obskur::rpg::StatusEnded>().connect<&Sink::ended>(sink);
    scene.events().sink<obskur::rpg::Died>().connect<&Sink::died>(sink);
    for (int i = 0; i < 30; ++i) scene.step(1.0f / 60.0f);
    CHECK(log == std::vector<std::string>{"ended slow"});
    CHECK(stats.get("speed") == 4.0);
    fx.apply(stats, "poison");
    for (int i = 0; i < 60; ++i) scene.step(1.0f / 60.0f);
    CHECK(stats.current("hp") == 4.0);
    for (int i = 0; i < 60; ++i) scene.step(1.0f / 60.0f);
    // The last tick lands on the expiry: both in the same step, the status system first.
    CHECK(log == std::vector<std::string>{"ended slow", "ended poison", "died hp"});
}

TEST_CASE(
    "restoring active effects checks the library, stack limits and tick phase before appending") {
    auto poison = effect("poison", 3.0, Stacking::Stack, 2);
    poison.tickInterval = 0.1;
    poison.tickStat = "hp";
    poison.tickAmount = -1;
    Actor a({poison, effect("ward", 0.0, Stacking::Refresh, 5), effect("focus", 1.0)});
    StatusEffects empty;
    CHECK_FALSE(empty.restoreActive("poison", 1, 1, 0, 0));
    auto& fx = a.effects;
    CHECK_FALSE(fx.restoreActive("absent", 1, 1, 0, 0));
    CHECK_FALSE(fx.restoreActive("poison", 0, 1, 0, 0));
    CHECK_FALSE(fx.restoreActive("poison", 3, 1, 0, 0));
    CHECK_FALSE(fx.restoreActive("ward", 2, -1, 0, 0));
    CHECK_FALSE(fx.restoreActive("ward", 1, -1, 0.02, 0));
    CHECK_FALSE(fx.restoreActive("poison", 1, 0, 0, 0));
    CHECK_FALSE(fx.restoreActive("poison", 1, -2, 0, 0));
    CHECK_FALSE(fx.restoreActive("poison", 1, std::numeric_limits<double>::infinity(), 0, 0));
    CHECK_FALSE(fx.restoreActive("poison", 1, 1, std::numeric_limits<double>::quiet_NaN(), 0));
    CHECK_FALSE(fx.restoreActive("poison", 1, 1, 0.1, 0));
    CHECK_FALSE(fx.restoreActive("poison", 1, 1, -0.01, 0));
    CHECK(fx.active().empty());

    // A tick can fire just before its exact boundary due to the engine's time tolerance.
    REQUIRE(fx.restoreActive("poison", 2, 1.0, -5e-10, 7));
    CHECK_FALSE(fx.restoreActive("poison", 1, 1, 0, 8));
    CHECK_FALSE(fx.restoreActive("ward", 1, -1, 0, 7));
    CHECK_FALSE(fx.restoreActive("ward", 1, -1, 0, 6));
    REQUIRE(fx.active().size() == 1);
    fx.tick(a.stats, 0.1);
    CHECK(a.stats.current("hp") == doctest::Approx(98.0));
    REQUIRE(fx.restoreActive("ward", 1, -1, 0, std::numeric_limits<std::uint64_t>::max()));
    REQUIRE(fx.apply(a.stats, "focus") == ApplyResult::Applied);
    REQUIRE(fx.active().size() == 3);
    CHECK(fx.active()[0].order < fx.active()[1].order);
    CHECK(fx.active()[1].order < fx.active()[2].order);
    CHECK(fx.remaining("ward") == -1.0);
}
