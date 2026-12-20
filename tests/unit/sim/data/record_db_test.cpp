#include "sim/assets/vfs.hpp"
#include "sim/data/record_db.hpp"
#include "sim/data/record_save.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace test_record_db {

using obskur::data::Ref;

struct Weapon {
    std::string id;
    std::string name;
    int damage = 1;
    float speed = 1.0f;
    bool twoHanded = false;
    Ref<Weapon> upgrade;
};
OBSKUR_RECORD(Weapon, id, name, damage, speed, twoHanded, upgrade)

} // namespace test_record_db

namespace {

using obskur::data::RecordDb;
using obskur::scene::FieldValue;
using test_record_db::Weapon;

std::string readFile(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}

struct Project {
    std::filesystem::path dir;
    obskur::assets::Vfs vfs;
    obskur::data::Records records;

    explicit Project(const char* name)
        : dir(std::filesystem::temp_directory_path() / "obskur_tests" / name) {
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir / "data" / "weapons");
        std::ofstream(dir / "data" / "weapons" / "swords.json", std::ios::binary) << R"({
  "sword": {"name": "Sword", "damage": 4, "upgrade": "great_sword"},
  "great_sword": {"base": "sword", "name": "Great sword", "damage": 9, "twoHanded": true,
                  "upgrade": ""}
})";
        REQUIRE(vfs.mount(dir));
        records.registerType<Weapon>("weapons");
        CHECK(records.load(vfs).empty());
    }
};

} // namespace

TEST_CASE("record types describe their fields for the Database panel") {
    Project p("record_db_types");
    const auto types = p.records.types();
    REQUIRE(types.size() == 1);
    CHECK(types[0].name == "Weapon");
    CHECK(types[0].folder == "weapons");
    REQUIRE(types[0].fields.size() == 6);
    CHECK(types[0].fields[2].name == "damage");
    CHECK(types[0].fields[2].widget == obskur::scene::FieldWidget::Int);
    CHECK(types[0].fields[2].defaultValue.number == 1.0);
    CHECK(types[0].fields[3].widget == obskur::scene::FieldWidget::Float);
    CHECK(types[0].fields[4].widget == obskur::scene::FieldWidget::Bool);
    CHECK(types[0].fields[5].refType == "Weapon");
}

TEST_CASE("the Database model lists, searches and reads values through bases and defaults") {
    Project p("record_db_list");
    RecordDb db(p.records, p.vfs, p.dir);
    const auto all = db.list("Weapon");
    REQUIRE(all.size() == 2);
    CHECK(all[0].id == "sword"); // file order
    CHECK(all[1].id == "great_sword");
    CHECK(all[1].base == "sword");
    CHECK(db.list("Weapon", "GREAT SWORD").size() == 1);
    CHECK(db.list("Weapon", "9").size() == 1); // a field's value
    CHECK(db.list("Weapon", "axe").empty());

    bool own = true;
    CHECK(db.value("Weapon", "great_sword", "damage", &own)->number == 9.0);
    CHECK(own);
    CHECK(db.value("Weapon", "great_sword", "speed", &own)->number == 1.0); // the default
    CHECK_FALSE(own);
    CHECK(db.value("Weapon", "sword", "twoHanded")->flag == false);
}

TEST_CASE("the Database model creates, duplicates, inherits and validates inline") {
    Project p("record_db_edit");
    RecordDb db(p.records, p.vfs, p.dir);
    std::string error;
    CHECK_FALSE(db.create("Weapon", "sword", {}, &error));
    CHECK(error == "Weapon sword exists already");
    CHECK_FALSE(db.create("Weapon", "bad id", {}, &error));
    REQUIRE(db.create("Weapon", "dagger"));
    REQUIRE(db.setField("Weapon", "dagger", "name", FieldValue::ofText("Dagger")));
    REQUIRE(db.setField("Weapon", "dagger", "damage", FieldValue::ofNumber(2.0)));
    REQUIRE(db.setField("Weapon", "dagger", "speed", FieldValue::ofNumber(1.5)));
    CHECK(db.dirtyFiles() == std::set<std::string>{"data/weapons/dagger.json"});
    CHECK(db.fileText("data/weapons/dagger.json") ==
          "{\n  \"dagger\": {\n    \"name\": \"Dagger\",\n    \"damage\": 2,\n    \"speed\": 1.5\n"
          "  }\n}\n");

    REQUIRE(db.duplicate("Weapon", "sword", "sword_copy"));
    REQUIRE(db.inherit("Weapon", "sword", "rusty_sword"));
    CHECK(db.base("Weapon", "rusty_sword") == "sword");
    CHECK(db.value("Weapon", "rusty_sword", "damage")->number == 4.0);
    std::vector<std::string> order;
    for (const auto& e : db.list("Weapon")) order.push_back(e.id);
    CHECK(order ==
          std::vector<std::string>{"dagger", "sword", "rusty_sword", "sword_copy", "great_sword"});

    // Inline validation: a reference to nothing is reported against its record.
    REQUIRE(db.setField("Weapon", "dagger", "upgrade", FieldValue::ofText("nothing")));
    db.validate();
    const auto issues = db.issuesFor("dagger");
    REQUIRE(issues.size() == 1);
    CHECK(issues[0].message == "dagger: upgrade refers to nothing, which does not exist");
    CHECK(db.issuesFor("sword").empty());
    REQUIRE(db.resetField("Weapon", "dagger", "upgrade"));
    CHECK(db.validate().empty());
    CHECK(p.records.find<Weapon>("dagger") == nullptr); // nothing saved yet
}

TEST_CASE("a record created in the Database model round-trips its file byte for byte") {
    Project p("record_db_save");
    std::string first;
    {
        RecordDb db(p.records, p.vfs, p.dir);
        REQUIRE(db.create("Weapon", "spear", "data/weapons/polearms.json"));
        REQUIRE(db.setBase("Weapon", "spear", "sword"));
        REQUIRE(db.setField("Weapon", "spear", "name", FieldValue::ofText("Spear \"long\"")));
        REQUIRE(db.setField("Weapon", "spear", "speed", FieldValue::ofNumber(0.85)));
        REQUIRE(db.setField("Weapon", "spear", "twoHanded", FieldValue::ofBool(true)));
        CHECK(db.save() == std::vector<std::string>{"data/weapons/polearms.json"});
        CHECK_FALSE(db.dirty());
        first = readFile(p.dir / "data" / "weapons" / "polearms.json");
        // The registry was loaded again and has it.
        const Weapon* spear = p.records.find<Weapon>("spear");
        REQUIRE(spear != nullptr);
        CHECK(spear->damage == 4); // from the base
        CHECK(spear->speed == doctest::Approx(0.85f));
        CHECK(spear->twoHanded);
    }
    {
        // A second session opens the saved file, marks it changed and saves it again.
        RecordDb db(p.records, p.vfs, p.dir);
        REQUIRE(db.setField("Weapon", "spear", "speed", FieldValue::ofNumber(0.85)));
        CHECK(db.save() == std::vector<std::string>{"data/weapons/polearms.json"});
        CHECK(readFile(p.dir / "data" / "weapons" / "polearms.json") == first);
    }
    CHECK(first ==
          "{\n  \"spear\": {\n    \"base\": \"sword\",\n    \"name\": \"Spear \\\"long\\\"\",\n"
          "    \"speed\": 0.85,\n    \"twoHanded\": true\n  }\n}\n");
}

TEST_CASE("record relationships follow typed references and bases without materializing fields") {
    Project p("record_db_links");
    RecordDb db(p.records, p.vfs, p.dir);
    REQUIRE(db.inherit("Weapon", "great_sword", "ancient"));
    REQUIRE(db.setField("Weapon", "great_sword", "upgrade", FieldValue::ofText("great_sword")));
    auto plan = db.previewRename("Weapon", "great_sword", "large");
    REQUIRE(plan);
    REQUIRE(db.applyRename(*plan));
    REQUIRE(db.lastRename());
    CHECK(db.lastRename()->from == "great_sword");
    bool own = true;
    CHECK(db.value("Weapon", "ancient", "upgrade", &own)->text == "large");
    CHECK_FALSE(own);
    CHECK(db.value("Weapon", "sword", "upgrade")->text == "large");
    CHECK_FALSE(db.setBase("Weapon", "sword", "ancient"));
    REQUIRE(db.create("Weapon", "dagger"));
    REQUIRE(db.undoRename());
    CHECK(db.contains("Weapon", "dagger"));
    CHECK(db.base("Weapon", "ancient") == "great_sword");
    CHECK(db.dirtyFiles().size() == 2);
    for (const auto& edge : db.links()) {
        if (edge.id == "ancient") REQUIRE(db.retarget(edge, "sword"));
        if (edge.id == "sword") REQUIRE(db.retarget(edge, "dagger"));
    }
    CHECK(db.value("Weapon", "sword", "upgrade")->text == "dagger");
    CHECK(db.base("Weapon", "ancient") == "sword");
    CHECK(db.validate().empty());
}

TEST_CASE("database rejects duplicate IDs and stale snapshots including previously clean files") {
    Project p("record_db_conflicts");
    RecordDb db(p.records, p.vfs, p.dir);
    const auto file = p.dir / "data/weapons/other.json";
    const auto plan = db.previewRename("Weapon", "sword", "sabre");
    REQUIRE(plan);
    std::ofstream(file) << R"({"sword":{}})";
    CHECK_FALSE(db.applyRename(*plan));
    db.open();
    CHECK_FALSE(db.previewRename("Weapon", "sword", "sabre"));
    std::ofstream(file) << R"({"dagger":{}})";
    db.open();
    const auto next = db.previewRename("Weapon", "sword", "sabre");
    REQUIRE(next);
    REQUIRE(db.applyRename(*next));
    std::ofstream(file) << R"({"dagger":{"upgrade":"sword"}})";
    CHECK(db.save().empty());
    CHECK(db.dirty());
    CHECK(p.records.find<Weapon>("sword"));
    CHECK(db.undoRename());
    db.open();
    REQUIRE(db.create("Weapon", "axe"));
    std::ofstream(p.dir / "data/weapons/axe.json") << "{}";
    CHECK(db.save().empty());
    CHECK(readFile(p.dir / "data/weapons/axe.json") == "{}");
}

TEST_CASE("database rolls back an earlier publication if the next file changed after staging") {
    using namespace obskur::data::detail;
    namespace fs = std::filesystem;
    Project p("record_db_rollback");
    const auto first = p.dir / "first";
    const std::string original = "unchanged";
    std::ofstream(first) << original;
    fs::create_hard_link(first, p.dir / "backup");
    std::ofstream(p.dir / "candidate") << "edited";
    std::ofstream(p.dir / "new") << "created";
    std::ofstream(p.dir / "second") << "other writer";
    std::vector<RecordEdit> edits{
        {"first", "edited", first, p.dir / "candidate", p.dir / "backup", &original},
        {"new", "created", p.dir / "live", p.dir / "new", {}, nullptr},
        {"second", "candidate", p.dir / "second", p.dir / "missing", {}, nullptr}};
    std::string failed;
    CHECK(publishBatch(edits, failed) == Publication::RolledBack);
    CHECK(failed == "second");
    CHECK(edits[0].installed);
    CHECK(edits[1].installed);
    CHECK(readFile(first) == original);
    CHECK(fs::equivalent(first, p.dir / "backup"));
    CHECK_FALSE(fs::exists(p.dir / "live"));
    CHECK(readFile(p.dir / "second") == "other writer");
}
