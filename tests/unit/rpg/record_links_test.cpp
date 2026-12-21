#include "core/local_file.hpp"
#include "rpg/items/items.hpp"
#include "rpg/quests/quests.hpp"
#include "rpg/record_links.hpp"
#include "rpg/records.hpp"
#include "rpg/shops/shops.hpp"
#include "sim/assets/vfs.hpp"
#include <algorithm>
#include <doctest/doctest.h>
#include <filesystem>
#include <fstream>
#include <ostream>

namespace {
using namespace obskur;
namespace fs = std::filesystem;
using data::RecordDb;
using scene::FieldValue;

struct Project {
    fs::path root;
    assets::Vfs vfs;
    data::Records records;
    void put(const std::string& path, std::string_view text) const {
        fs::create_directories((root / path).parent_path());
        std::ofstream(root / path, std::ios::binary) << text;
    }
    explicit Project(const char* name) : root(fs::temp_directory_path() / "obskur_tests" / name) {
        fs::remove_all(root);
        put("data/items/rewards.json", R"({
          "bell":{"name":"Silver bell","description":"bell","value":12},
          "bell_old":{"base":"bell","value":4},"coin":{"category":"currency"}
        })");
        put("data/loot/drop.json",
            R"({"drops":{"entries":"bell w1 x2, bell_old w2, nothing w1","guaranteed":"bell x1"},"boss":{"entries":"table:drops w1"}})");
        put("data/enemies/actors.json", R"({"guardian":{"loot":"boss","name":"bell"}})");
        put("data/quests/bell.json",
            R"({"ring":{"stages":"get","rewards":"flag bell,  bell 2, xp 1"}})");
        put("data/quest_stages/get.json",
            R"({"ring.get":{"objectives":"collect bell 2 \"Find bell\"; defeat guardian","rewards":"bell"}})");
        put("data/shops/stall.json",
            R"({"stall":{"currency":"coin","stock":"bell x4 if flag:bell restock 1d, bell_old x3"},"other":{"base":"stall"}})");
        put("scripts/drops.lua", "give(prefix .. suffix)");
        put("story/shop.ink", "~ give(\"bell\")");
        put("story/shop.ink.json", "{}");
        REQUIRE(vfs.mount(root));
        rpg::registerRecords(records);
        REQUIRE(records.load(vfs).empty());
    }
    RecordDb db() { return RecordDb(records, vfs, root, rpg::recordGrammar()); }
};

TEST_CASE(
    "database rename previews item rewards through loot, quests and shops and undoes as a unit") {
    Project p("links_preview");
    auto db = p.db();
    REQUIRE(db.validate().empty());
    auto links = db.links();
    CHECK(std::ranges::count(links, "bell", &RecordDb::Link::target) == 7);
    REQUIRE(db.setField("ItemDef", "bell", "value", FieldValue::ofNumber(18)));
    const auto dirty = db.dirtyFiles();
    const auto before = db.fileText("data/items/rewards.json");
    std::string why;
    const auto plan = db.previewRename("ItemDef", "bell", "sun_bell", &why);
    REQUIRE_MESSAGE(plan, why);
    REQUIRE(plan->changes.size() == 5);
    CHECK(plan->manual ==
          std::vector<std::string>{"scripts/drops.lua", "story/shop.ink", "story/shop.ink.json"});
    CHECK(db.fileText("data/items/rewards.json") == before);
    CHECK(db.dirtyFiles() == dirty);
    for (const auto& change : plan->changes) {
        CHECK(db.fileText(change.file) == change.before);
        CHECK(change.after.find("sun_bell") != std::string::npos);
    }
    REQUIRE(db.applyRename(*plan, &why));
    CHECK(db.validate().empty());
    CHECK(db.base("ItemDef", "bell_old") == "sun_bell");
    CHECK(db.value("ItemDef", "sun_bell", "description")->text == "bell");
    CHECK(db.value("QuestDef", "ring", "rewards")->text == "flag bell,  sun_bell 2, xp 1");
    CHECK(db.value("QuestStageDef", "ring.get", "objectives")->text ==
          "collect sun_bell 2 \"Find bell\"; defeat guardian");
    bool own = true;
    CHECK(db.value("ShopDef", "other", "stock", &own)->text ==
          "sun_bell x4 if flag:bell restock 1d, bell_old x3");
    CHECK_FALSE(own);
    CHECK(db.value("EnemyDef", "guardian", "loot")->text == "boss");
    CHECK(db.value("LootTableDef", "drops", "entries")->text ==
          "sun_bell w1 x2, bell_old w2, nothing w1");
    CHECK(db.value("LootTableDef", "drops", "guaranteed")->text == "sun_bell x1");
    CHECK(p.records.find<rpg::ItemDef>("bell"));
    CHECK_FALSE(p.records.find<rpg::ItemDef>("sun_bell"));
    REQUIRE(db.undoRename());
    CHECK(db.fileText("data/items/rewards.json") == before);
    CHECK(db.dirtyFiles() == dirty);
    CHECK(db.links() == links);
    CHECK(db.validate().empty());
    CHECK_FALSE(db.undoRename());
    REQUIRE(db.applyRename(*plan));
    REQUIRE(db.save(&why).size() == 5);
    CHECK_FALSE(db.dirty());
    CHECK_FALSE(db.undoRename());
    auto reopened = p.db();
    CHECK(reopened.validate().empty());
    CHECK(reopened.links() == db.links());
    CHECK(p.records.find<rpg::ItemDef>("sun_bell")->value == 18);
    CHECK(p.records.find<rpg::ShopDef>("other")->stock.starts_with("sun_bell x4"));
    CHECK(readLocalText(p.root / "scripts/drops.lua") == "give(prefix .. suffix)");
    CHECK(readLocalText(p.root / "story/shop.ink") == "~ give(\"bell\")");
    CHECK_FALSE(fs::exists(p.root / ".obskur-records-pending"));
}

TEST_CASE("database rename refuses stale, ambiguous and reserved replacements") {
    Project p("links_stale");
    auto db = p.db();
    for (auto invalid : {"", "bad id", "bell_old", "flag", "nothing", "xp"}) {
        CAPTURE(invalid);
        std::string error;
        CHECK_FALSE(db.previewRename("ItemDef", "bell", invalid, &error));
        CHECK_FALSE(error.empty());
    }
    CHECK_FALSE(db.previewRename("ItemDef", "absent", "new"));
    CHECK_FALSE(db.previewRename("EnemyDef", "guardian", "any"));
    CHECK_FALSE(db.previewRename("QuestDef", "ring", "other"));
    CHECK_FALSE(db.previewRename("QuestStageDef", "ring.get", "ring.new"));
    auto plan = db.previewRename("ItemDef", "bell", "gem");
    REQUIRE(plan);
    auto tampered = *plan;
    tampered.changes.front().after = "{}";
    CHECK_FALSE(db.applyRename(tampered));
    CHECK_FALSE(db.dirty());
    REQUIRE(db.setField("ItemDef", "bell", "value", FieldValue::ofNumber(3)));
    CHECK_FALSE(db.applyRename(*plan));
    REQUIRE(db.resetField("ItemDef", "bell", "value"));
    plan = db.previewRename("ItemDef", "bell", "gem");
    REQUIRE(plan);
    REQUIRE(db.applyRename(*plan));
    REQUIRE(db.setField("ItemDef", "gem", "value", FieldValue::ofNumber(5)));
    CHECK_FALSE(db.undoRename());
    CHECK(db.value("ItemDef", "gem", "value")->number == 5);
    db.open();
    CHECK_FALSE(db.undoRename());
    CHECK(db.contains("ItemDef", "bell"));
}

TEST_CASE("database reference picker changes exactly one token and revalidates missing links") {
    Project p("links_picker");
    auto db = p.db();
    REQUIRE(db.setField("ShopDef", "stall", "stock", FieldValue::ofText("missing x2, bell x1")));
    CHECK_FALSE(db.validate().empty());
    CHECK_FALSE(db.issuesFor("stall").empty());
    CHECK(db.save().empty());
    auto links = db.links();
    auto stale = std::ranges::find(links, "missing", &RecordDb::Link::target);
    REQUIRE(stale != links.end());
    CHECK_FALSE(db.retarget(*stale, "unknown"));
    CHECK_FALSE(db.retarget(*stale, "bell")); // duplicate stock line
    REQUIRE(db.retarget(*stale, "bell_old"));
    CHECK_FALSE(db.retarget(*stale, "bell"));
    CHECK(db.value("ShopDef", "stall", "stock")->text == "bell_old x2, bell x1");
    CHECK(db.validate().empty());
    auto table = db.previewRename("LootTableDef", "drops", "rare");
    REQUIRE(table);
    REQUIRE(db.applyRename(*table));
    CHECK(db.value("LootTableDef", "boss", "entries")->text == "table:rare w1");
    REQUIRE(db.undoRename());
    table = db.previewRename("LootTableDef", "boss", "rare");
    REQUIRE(table);
    REQUIRE(db.applyRename(*table));
    CHECK(db.value("EnemyDef", "guardian", "loot")->text == "rare");
    CHECK(db.validate().empty());
}

TEST_CASE("database publication preflights every path and respects existing recovery copies") {
    Project p("links_conflict");
    auto db = p.db();
    auto plan = db.previewRename("ItemDef", "bell", "gem");
    REQUIRE(plan);
    REQUIRE(db.applyRename(*plan));
    std::string why;
    const auto file = p.root / "data/items/rewards.json";
    const auto original = readLocalText(file);
    const auto shop = readLocalText(p.root / "data/shops/stall.json");
    REQUIRE(shop);
    p.put("data/shops/stall.json", "{}");
    CHECK(db.save(&why).empty());
    CHECK_FALSE(why.empty());
    CHECK(db.dirty());
    CHECK(readLocalText(file) == original);
    CHECK(readLocalText(p.root / "data/shops/stall.json") == "{}");
    p.put("data/shops/stall.json", *shop);
    p.put(".obskur-records-pending/after/prior", "keep");
    CHECK(db.save().empty());
    CHECK(readLocalText(file) == original);
    CHECK(readLocalText(p.root / ".obskur-records-pending/after/prior") == "keep");
    REQUIRE(db.undoRename());
    CHECK_FALSE(db.dirty());
    CHECK_FALSE(db.create("ItemDef", "bad", "data/items/../other.json"));
}
} // namespace

TEST_CASE("record grammar maps only ID tokens in authored RPG fields") {
    const auto grammar = rpg::recordGrammar();
    auto ids = [&](std::string_view folder, std::string_view key, std::string_view value) {
        std::string result;
        for (auto& token : grammar.parse(folder, key, value)) {
            if (!result.empty()) result += " ";
            result += token.folder + "/" + std::string(value.substr(token.offset, token.length));
        }
        return result;
    };
    CHECK(ids("quest_stages", "objectives",
              R"(defeat any 3; talk mira; custom bell "collect bell")") == "npcs/mira");
    CHECK(ids("enemies", "healthStat", "life") == "stats/life");
    CHECK(ids("enemies", "faction", "evil") == "factions/evil");
    CHECK(ids("enemies", "phases", "0.5 alert, 0.1 angry") == "brains/alert brains/angry");
    CHECK(ids("encounters", "enemies", "bat 3 slime 1") == "enemies/bat enemies/slime");
    CHECK(ids("npcs", "shop", "store") == "shops/store");
    CHECK(ids("brains", "abilities", "cast 1, hit 2") == "abilities/cast abilities/hit");
    CHECK(ids("brains", "ranges", "cast 4-5") == "abilities/cast");
    CHECK(ids("abilities", "combo", "a b , c") == "abilities/a abilities/b abilities/c");
    CHECK(ids("abilities", "cancelInto", "roll") == "abilities/roll");
    CHECK(ids("abilities", "projectile", "stone") == "projectiles/stone");
    CHECK(ids("abilities", "selfStatus", "invisible") == "statuses/invisible");
    CHECK(ids("projectiles", "onHit", "stun") == "statuses/stun");
    CHECK(ids("items", "abilities", "cast, run") == "abilities/cast abilities/run");
    CHECK(ids("items", "use", "status poison; heal hp 10") == "statuses/poison stats/hp");
    CHECK(ids("factions", "allies", "a b, c") == "factions/a factions/b factions/c");
    CHECK(ids("abilities", "cost", "hp 1, stamina 2") == "stats/hp stats/stamina");
    CHECK(ids("enemies", "stats", "hp 40 attack 3") == "stats/hp stats/attack");
    CHECK(ids("brains", "healthStat", "hp") == "stats/hp");
    CHECK(ids("combat", "attackStat", "power") == "stats/power");
    CHECK(ids("statuses", "tickStat", "life") == "stats/life");
    CHECK(ids("items", "description", "status poison").empty());
}

TEST_CASE("shipped RPG examples resolve their authored references in the database") {
    for (const auto* name : {"sample", "belfry", "river", "courtyard", "courtyard-dusk"}) {
        CAPTURE(name);
        const auto root = fs::path(OBSKUR_SOURCE_DIR) / "games" / name;
        assets::Vfs vfs;
        REQUIRE(vfs.mount(root));
        data::Records records;
        rpg::registerRecords(records);
        RecordDb db(records, vfs, root, rpg::recordGrammar());
        for (const auto& issue : db.validate()) FAIL_CHECK(issue.text());
    }
}

TEST_CASE("a rename cannot silently break an implicit shop currency") {
    Project p("links_default");
    auto db = p.db();
    REQUIRE(db.create("ItemDef", "gold"));
    REQUIRE(db.resetField("ShopDef", "stall", "currency"));
    std::string error;
    CHECK_FALSE(db.previewRename("ItemDef", "gold", "crown", &error));
    CHECK(error.find("currency") != std::string::npos);
    REQUIRE(db.setField("ShopDef", "stall", "currency", FieldValue::ofText("gold")));
    auto plan = db.previewRename("ItemDef", "gold", "crown");
    REQUIRE(plan);
    REQUIRE(db.applyRename(*plan));
    bool own = true;
    CHECK(db.value("ShopDef", "other", "currency", &own)->text == "crown");
    CHECK_FALSE(own);
}

TEST_CASE(
    "database validation links a broken stock reference by source file even when IDs coincide") {
    using namespace obskur;
    Project p("links_issues");
    p.put("data/items/other.json", R"({"stall":{"name":"Shared name"}})");
    auto db = p.db();
    REQUIRE(db.validate().empty());
    REQUIRE(db.setField("ShopDef", "stall", "stock", FieldValue::ofText("absent x1 if flag:gate")));
    REQUIRE(db.validate().size() == 1);
    auto issue = db.issues().front();
    auto target = db.issueTarget(issue);
    REQUIRE(target);
    CHECK(target->type == "ShopDef");
    CHECK(target->id == "stall");
    CHECK(db.issuesFor("stall", "ItemDef").empty());
    CHECK(db.issuesFor("missing", "ShopDef").empty());
    CHECK(db.issuesFor("stall", "ShopDef").size() == 1);
    CHECK_FALSE(db.issueTarget({"data/shops/stall.json", 0, "invalid file"}));
    CHECK_FALSE(db.issueTarget({"data/shops/stall.json", 0, ": missing id"}));
    CHECK_FALSE(db.issueTarget({"data/shops/missing.json", 0, issue.message}));
    CHECK_FALSE(db.issueTarget({"data/shops/stall.json", 0, "other_id: invalid"}));
    std::string error;
    CHECK(db.save(&error).empty());
    CHECK_FALSE(error.empty());
    REQUIRE(db.setField("ShopDef", "stall", "stock", FieldValue::ofText("bell x1 if flag:gate")));
    CHECK(db.validate().empty());
    CHECK(db.save().size() == 1);
    CHECK(db.issues().empty());
    REQUIRE(db.remove("ShopDef", "stall"));
    CHECK_FALSE(db.issueTarget(issue));
}

TEST_CASE("crafting references follow database item renames without changing amounts") {
    Project p("crafting_links");
    p.put("data/gathering/post.json", R"({"post":{"output":"bell x3, coin"}})");
    p.put("data/recipes/post.json",
          R"({"stamp":{"ingredients":"coin, bell x2","output":"bell x3"}})");
    REQUIRE(p.records.load(p.vfs).empty());
    auto db = p.db();
    std::string why;
    auto plan = db.previewRename("ItemDef", "bell", "sun_bell", &why);
    REQUIRE_MESSAGE(plan, why);
    REQUIRE(db.applyRename(*plan, &why));
    REQUIRE(db.validate().empty());
    CHECK(db.value("RecipeDef", "stamp", "ingredients")->text == "coin, sun_bell x2");
    CHECK(db.value("RecipeDef", "stamp", "output")->text == "sun_bell x3");
    CHECK(db.value("GatheringDef", "post", "output")->text == "sun_bell x3, coin");
}
