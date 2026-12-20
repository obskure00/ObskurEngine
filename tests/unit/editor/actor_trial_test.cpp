#include "editor/actor_trial.hpp"
#include "rpg/project_runtime.hpp"
#include "rpg/record_links.hpp"
#include "rpg/records.hpp"
#include "sim/assets/vfs.hpp"
#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <ostream>

namespace {
namespace fs = std::filesystem;
using namespace obskur;
using namespace obskur::editor;
using scene::FieldValue;

TEST_CASE(
    "actor arena samples both Ashbell phases without loading the scene or changing the registry") {
    assets::Vfs vfs;
    const auto root = fs::path(OBSKUR_SOURCE_DIR) / "games/belfry";
    REQUIRE(vfs.mount(root));
    data::Records registry;
    rpg::registerRecords(registry);
    REQUIRE(registry.load(vfs).empty());
    data::RecordDb db(registry, vfs, root, rpg::recordGrammar());
    ActorSetup setup;
    setup.enemy = "warden";
    std::string error;
    auto first = runActorTrial(db, setup, error);
    REQUIRE_MESSAGE(first, error);
    CHECK(first->brain == "watch");
    CHECK(first->ability == "toll");
    CHECK(first->area);
    CHECK(first->offset == 23);
    CHECK(first->radius == 26);
    CHECK(first->normal == 8);
    CHECK(first->expected == first->measured);
    REQUIRE_FALSE(first->transitions.empty());
    CHECK(first->transitions.back() == "attack");
    CHECK(first->drops.empty());
    setup.health = 50;
    auto next = runActorTrial(db, setup, error);
    REQUIRE_MESSAGE(next, error);
    CHECK(next->phase == 1);
    CHECK(next->brain == "storm");
    CHECK(next->ability == "cinder");
    CHECK(next->projectile);
    CHECK(next->projectileRadius == 4);
    CHECK(next == runActorTrial(db, setup, error));
    CHECK_FALSE(db.dirty());

    // Reproduce the unsaved walkthrough on the same Ashbell records.
    REQUIRE(db.create("ItemDef", "shard"));
    REQUIRE(db.setField("ItemDef", "shard", "name", FieldValue::ofText("Shard")));
    REQUIRE(db.create("LootTableDef", "splinters"));
    REQUIRE(db.setField("LootTableDef", "splinters", "entries",
                        FieldValue::ofText("shard w1 x1-3, nothing w1")));
    REQUIRE(db.create("AbilityDef", "pulse"));
    REQUIRE(db.setField("AbilityDef", "pulse", "effects", FieldValue::ofText("area")));
    REQUIRE(db.setField("AbilityDef", "pulse", "power", FieldValue::ofNumber(150)));
    REQUIRE(db.setField("AbilityDef", "pulse", "clip", FieldValue::ofText("attack")));
    REQUIRE(db.create("BrainDef", "ringer"));
    REQUIRE(db.setField("BrainDef", "ringer", "abilities", FieldValue::ofText("pulse 1")));
    REQUIRE(db.create("EnemyDef", "novice"));
    REQUIRE(db.setField("EnemyDef", "novice", "brain", FieldValue::ofText("ringer")));
    REQUIRE(db.setField("EnemyDef", "novice", "stats", FieldValue::ofText("hp 30, attack 10")));
    REQUIRE(db.setField("EnemyDef", "novice", "loot", FieldValue::ofText("splinters")));
    setup.health = 100;
    setup.enemy = "novice";
    auto sample = runActorTrial(db, setup, error);
    REQUIRE_MESSAGE(sample, error);
    CHECK(sample->ability == "pulse");
    CHECK(sample->measured == 15);
    REQUIRE(sample->drops.size() == 1);
    CHECK(sample->drops.front().chance == 0.5);
    CHECK(sample->drops.front().mean == 1);
    CHECK(sample->drops.front().observed > 400);
    CHECK(sample->drops.front().observed < 600);
    CHECK_FALSE(registry.find<rpg::EnemyDef>("novice"));
    db.open();
    CHECK_FALSE(db.contains("EnemyDef", "novice"));
}
} // namespace

namespace {
struct Draft {
    fs::path folder;
    assets::Vfs vfs;
    data::Records registry;
    void put(const char* type, const char* text) const {
        auto dir = folder / "data" / type;
        fs::create_directories(dir);
        std::ofstream(dir / "defs.json") << text;
    }
    explicit Draft(const char* name) : folder(fs::temp_directory_path() / "obskur_tests" / name) {
        fs::remove_all(folder);
        put("stats",
            R"({"hp":{"value":50,"resource":true},"attack":{},"crit":{"max":1},"defence":{}})");
        put("classes", R"({"scout":{"curve":"basic","growth":"defence 2"}})");
        put("levels", R"({"basic":{"maxLevel":10}})");
        put("factions", R"({"party":{},"monsters":{}})");
        put("items", R"({"cap":{"slot":"head","modifiers":"defence +3"},"gem":{},"coin":{}})");
        put("loot", R"({"pouch":{"entries":"gem w1 x1-3, nothing w1"}})");
        REQUIRE(vfs.mount(folder));
        rpg::registerRecords(registry);
        REQUIRE(registry.load(vfs).empty());
    }
    data::RecordDb build() {
        data::RecordDb db(registry, vfs, folder, rpg::recordGrammar());
        REQUIRE(db.create("EnemyDef", "oracle"));
        REQUIRE(db.setField("EnemyDef", "oracle", "level", FieldValue::ofNumber(3)));
        REQUIRE(
            db.setField("EnemyDef", "oracle", "stats", FieldValue::ofText("attack 10, crit 0.25")));
        REQUIRE(db.create("AbilityDef", "spark"));
        REQUIRE(db.setField("AbilityDef", "spark", "effects", FieldValue::ofText("area")));
        REQUIRE(db.setField("AbilityDef", "spark", "power", FieldValue::ofNumber(150)));
        REQUIRE(db.setField("AbilityDef", "spark", "clip", FieldValue::ofText("cast")));
        REQUIRE(db.create("BrainDef", "caster"));
        REQUIRE(db.setField("BrainDef", "caster", "abilities", FieldValue::ofText("spark 1")));
        REQUIRE(db.setField("EnemyDef", "oracle", "brain", FieldValue::ofText("caster")));
        REQUIRE(db.create("LootTableDef", "cache"));
        REQUIRE(
            db.setField("LootTableDef", "cache", "entries",
                        FieldValue::ofText("table:pouch w2, coin w1, nothing w1, cap w10 L4-6")));
        REQUIRE(db.setField("LootTableDef", "cache", "guaranteed", FieldValue::ofText("coin x2")));
        REQUIRE(db.setField("LootTableDef", "cache", "rolls", FieldValue::ofNumber(2)));
        REQUIRE(db.setField("EnemyDef", "oracle", "loot", FieldValue::ofText("cache")));
        return db;
    }
};

TEST_CASE("draft actor predicts damage and level filtered nested drops against seeded trials") {
    Draft project("draft_actor");
    auto db = project.build();
    const auto files = db.dirtyFiles();
    ActorSetup setup;
    setup.enemy = "oracle";
    setup.character = "scout";
    setup.equipment = "cap";
    setup.level = 2;
    setup.samples = 10000;
    std::string error;
    auto result = runActorTrial(db, setup, error);
    REQUIRE_MESSAGE(result, error);
    CHECK(result->transitions == std::vector<std::string>{"idle", "chase", "attack"});
    CHECK(result->ability == "spark");
    CHECK(result->clip == "cast");
    CHECK(result->attack == 10);
    CHECK(result->defence == 5);
    CHECK(result->normal == 10);
    CHECK(result->critical == 15);
    CHECK(result->expected == 11.25);
    CHECK(result->measured == doctest::Approx(11.25).epsilon(0.01));
    CHECK(result->crits > 2300);
    CHECK(result->crits < 2700);
    REQUIRE(result->drops.size() == 2);
    const auto& coin = result->drops[0];
    CHECK(coin.item == "coin");
    CHECK(coin.chance == 1);
    CHECK(coin.observed == setup.samples);
    CHECK(coin.mean == 2.5);
    CHECK(coin.units > 24500);
    CHECK(coin.units < 25500);
    const auto& gem = result->drops[1];
    CHECK(gem.item == "gem");
    CHECK(gem.chance == 0.4375); // two rolls, 1 - (1 - 0.5 * 0.5)^2
    CHECK(gem.mean == 1);
    CHECK(gem.units > 9400);
    CHECK(gem.units < 10600);
    CHECK(gem.observed > 4150);
    CHECK(gem.observed < 4600);
    CHECK(runActorTrial(db, setup, error) == result);
    CHECK(db.dirtyFiles() == files);
    CHECK_FALSE(project.registry.find<rpg::EnemyDef>("oracle"));
    CHECK_FALSE(fs::exists(project.folder / "data/enemies/oracle.json"));
    setup.equipment.clear();
    auto without = runActorTrial(db, setup, error);
    REQUIRE(without);
    CHECK(without->normal == 13);
    CHECK(without->drops == result->drops);
    REQUIRE(db.save(&error).size() == files.size());
    db.open();
    CHECK(runActorTrial(db, setup, error) == without);
    REQUIRE(db.create("DamageRulesDef", "rules"));
    REQUIRE(db.setField("DamageRulesDef", "rules", "formula", FieldValue::ofText("power/10")));
    auto revised = runActorTrial(db, setup, error);
    REQUIRE_MESSAGE(revised, error);
    CHECK(revised->normal == 15);
    CHECK(revised->critical == 23);
    CHECK(revised->formula == "power/10");
}

TEST_CASE("actor trial rejects bad drafts and unreasonable sample or drop budgets") {
    Draft project("invalid_actor");
    auto db = project.build();
    ActorSetup setup;
    setup.enemy = "oracle";
    auto refuse = [&](ActorSetup input) {
        std::string error;
        CHECK_FALSE(runActorTrial(db, input, error));
        CHECK_FALSE(error.empty());
    };
    auto bad = setup;
    bad.samples = 10001;
    refuse(bad);
    bad = setup;
    bad.seed = -1;
    refuse(bad);
    bad = setup;
    bad.distance = 96;
    refuse(bad);
    bad = setup;
    bad.faction = "monsters";
    refuse(bad);
    bad = setup;
    bad.faction = "unknown";
    refuse(bad);
    bad = setup;
    bad.enemy = "absent";
    refuse(bad);
    bad = setup;
    bad.equipment = "gem";
    refuse(bad);
    bad = setup;
    bad.character = "scout";
    bad.level = 11;
    refuse(bad);
    bad.character = "missing";
    refuse(bad);
    REQUIRE(db.setField("EnemyDef", "oracle", "brain", FieldValue::ofText("absent")));
    refuse(setup);
    REQUIRE(db.resetField("EnemyDef", "oracle", "brain"));
    refuse(setup);
    REQUIRE(db.setField("EnemyDef", "oracle", "brain", FieldValue::ofText("caster")));
    REQUIRE(db.setField("LootTableDef", "cache", "rolls", FieldValue::ofNumber(10000000)));
    refuse(setup);
    REQUIRE(db.resetField("LootTableDef", "cache", "rolls"));
    for (auto entry :
         {"table:cache", "gem w2147483647, coin w2147483647, nothing w9", "gem x2147483647"}) {
        CAPTURE(entry);
        REQUIRE(db.setField("LootTableDef", "cache", "entries", FieldValue::ofText(entry)));
        refuse(setup);
    }
    CHECK(db.dirty());
    CHECK_FALSE(project.registry.find<rpg::EnemyDef>("oracle"));
}
} // namespace
