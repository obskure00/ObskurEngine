#include "sim/assets/vfs.hpp"
#include "sim/data/records.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

namespace test_records {

using obskur::data::Ref;

struct Item {
    std::string id;
    std::string name;
    int price = 0;
    float weight = 1.0f;
    bool stackable = false;
    Ref<Item> upgrade;
};
OBSKUR_RECORD(Item, id, name, price, weight, stackable, upgrade)

struct Enemy {
    std::string id;
    std::string name;
    int hp = 10;
    Ref<Item> drop;
};
OBSKUR_RECORD(Enemy, id, name, hp, drop)

} // namespace test_records

namespace {

using test_records::Enemy;
using test_records::Item;

struct Project {
    std::filesystem::path dir;
    obskur::assets::Vfs vfs;
    obskur::data::Records records;

    explicit Project(const char* name)
        : dir(std::filesystem::temp_directory_path() / "obskur_tests" / name) {
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir / "data" / "items");
        std::filesystem::create_directories(dir / "data" / "enemies");
        REQUIRE(vfs.mount(dir));
        records.registerType<Item>("items");
        records.registerType<Enemy>("enemies");
    }
    void write(const char* path, const std::string& text) {
        const auto file = dir / path;
        const bool existed = std::filesystem::exists(file);
        const auto before =
            existed ? std::filesystem::last_write_time(file) : std::filesystem::file_time_type{};
        std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
        if (existed) {
            // A later time than before, whatever the file system's resolution.
            std::filesystem::last_write_time(file, before + std::chrono::seconds(2));
        }
    }
    std::vector<std::string> issues() {
        std::vector<std::string> out;
        for (const auto& i : records.lastIssues()) out.push_back(i.text());
        return out;
    }
};

} // namespace

TEST_CASE("records load from every file of their folder, with typed references") {
    Project p("records_load");
    p.write("data/items/weapons.json", R"({
  "item.iron_sword": { "name": "Iron sword", "price": 30, "weight": 3.5,
                       "upgrade": "item.steel_sword" },
  "item.steel_sword": { "name": "Steel sword", "price": 80 }
})");
    p.write("data/items/misc.json",
            R"({ "item.potion": { "name": "Potion", "stackable": true } })");
    p.write("data/enemies/slimes.json",
            R"({ "enemy.slime": { "name": "Slime", "hp": 6, "drop": "item.potion" } })");
    CHECK(p.records.load(p.vfs).empty());
    CHECK(p.records.size() == 4);
    CHECK(p.records.ids<Item>() ==
          std::vector<std::string>{"item.iron_sword", "item.potion", "item.steel_sword"});
    const Item* sword = p.records.find<Item>("item.iron_sword");
    REQUIRE(sword != nullptr);
    CHECK(sword->id == "item.iron_sword"); // the id field gets the record's id
    CHECK(sword->name == "Iron sword");
    CHECK(sword->price == 30);
    CHECK(sword->weight == doctest::Approx(3.5f));
    CHECK_FALSE(sword->stackable);
    const Item* steel = p.records.get(sword->upgrade);
    REQUIRE(steel != nullptr);
    CHECK(steel->name == "Steel sword");
    CHECK(steel->weight == doctest::Approx(1.0f)); // the struct's default
    CHECK(p.records.find<Item>("item.potion")->stackable);
    const Enemy* slime = p.records.find<Enemy>("enemy.slime");
    REQUIRE(slime != nullptr);
    CHECK(p.records.get(slime->drop)->name == "Potion");
    CHECK(p.records.find<Enemy>("item.potion") == nullptr); // ids are per type
    const auto origin = p.records.origin<Item>("item.steel_sword");
    REQUIRE(origin);
    CHECK(origin->file == "data/items/weapons.json");
    CHECK(origin->line == 4);
}

TEST_CASE("records inherit from a base record and override its fields") {
    Project p("records_inherit");
    p.write("data/enemies/slimes.json", R"({
  "enemy.slime": { "name": "Slime", "hp": 6, "drop": "item.goo" },
  "enemy.big_slime": { "base": "enemy.slime", "name": "Big slime", "hp": 20 },
  "enemy.king_slime": { "base": "enemy.big_slime", "name": "King slime" }
})");
    p.write("data/items/goo.json", R"({ "item.goo": { "name": "Goo" } })");
    CHECK(p.records.load(p.vfs).empty());
    const Enemy* king = p.records.find<Enemy>("enemy.king_slime");
    REQUIRE(king != nullptr);
    CHECK(king->id == "enemy.king_slime");
    CHECK(king->name == "King slime");
    CHECK(king->hp == 20);           // from big_slime
    CHECK(king->drop.id == "item.goo"); // from slime
    CHECK(p.records.find<Enemy>("enemy.big_slime")->hp == 20);
    CHECK(p.records.find<Enemy>("enemy.slime")->hp == 6);
}

TEST_CASE("record errors name the file and line: dangling references, duplicates, bad fields") {
    Project p("records_errors");
    p.write("data/items/a.json", R"({
  "item.a": { "name": "A", "upgrade": "item.nowhere" },
  "item.b": { "name": "B", "price": "cheap" },
  "item.c": { "name": "C", "colour": "red" }
})");
    p.write("data/items/b.json", R"({
  "item.d": { "name": "D" },
  "item.a": { "name": "A again" }
})");
    p.write("data/enemies/e.json", R"({
  "enemy.x": { "base": "enemy.missing" },
  "enemy.loop1": { "base": "enemy.loop2" },
  "enemy.loop2": { "base": "enemy.loop1" }
})");
    p.write("data/enemies/broken.json", "{ \"enemy.y\": { \"hp\": 3 }\n  oops }");
    const auto issues = p.records.load(p.vfs);
    const auto text = p.issues();
    const auto has = [&](const std::string& s) {
        return std::find(text.begin(), text.end(), s) != text.end();
    };
    CHECK(has("data/items/a.json:2: item.a: upgrade refers to item.nowhere, which does not exist"));
    CHECK(has("data/items/a.json:3: item.b: price: the value does not fit"));
    CHECK(has("data/items/a.json:4: item.c: Item has no field colour"));
    CHECK(has("data/items/b.json:3: item.a: duplicate id (first in data/items/a.json:2)"));
    CHECK(has("data/enemies/e.json:2: enemy.x: base enemy.missing is not a Enemy record"));
    CHECK(has("data/enemies/broken.json:2: not a JSON object of records"));
    bool loop = false;
    for (const auto& t : text) loop = loop || t.find("base chain loops") != std::string::npos;
    CHECK(loop);
    // The good records still load; the broken ones are left out.
    CHECK(p.records.find<Item>("item.a") != nullptr);
    CHECK(p.records.find<Item>("item.d") != nullptr);
    CHECK(p.records.find<Item>("item.b") == nullptr);
    CHECK(p.records.find<Enemy>("enemy.x") == nullptr);
    CHECK(issues.size() == text.size());
}

TEST_CASE("a changed record file reloads") {
    Project p("records_reload");
    p.write("data/items/a.json", R"({ "item.a": { "name": "A", "price": 1 } })");
    CHECK(p.records.load(p.vfs).empty());
    CHECK(p.records.reloadChanged(p.vfs).empty()); // nothing changed
    p.write("data/items/a.json", R"({ "item.a": { "name": "A", "price": 2 } })");
    CHECK(p.records.reloadChanged(p.vfs) == std::vector<std::string>{"data/items/a.json"});
    CHECK(p.records.find<Item>("item.a")->price == 2);
    // A new file appears; a file vanishes.
    p.write("data/items/b.json", R"({ "item.b": { "name": "B" } })");
    CHECK(p.records.reloadChanged(p.vfs) == std::vector<std::string>{"data/items/b.json"});
    CHECK(p.records.find<Item>("item.b") != nullptr);
    std::filesystem::remove(p.dir / "data/items/b.json");
    CHECK(p.records.reloadChanged(p.vfs) == std::vector<std::string>{"data/items/b.json"});
    CHECK(p.records.find<Item>("item.b") == nullptr);
    CHECK(p.records.lastIssues().empty());
}

TEST_CASE("validated record reload commits a complete snapshot or preserves the old one") {
    Project p("records_staged");
    p.write("data/items/a.json", R"({"sword":{"price":9}})");
    REQUIRE(p.records.load(p.vfs).empty());
    const auto* original = p.records.find<Item>("sword");
    REQUIRE(original);
    int attempts = 0;
    auto validate = [&](const obskur::data::Records& staged,
                        const std::vector<std::string>& files) -> std::optional<std::string> {
        ++attempts;
        CHECK_FALSE(files.empty());
        auto* sword = staged.find<Item>("sword");
        if (!sword || sword->price < 1) return "sword is missing or free";
        return std::nullopt;
    };
    p.write("data/items/a.json", "{");
    CHECK(p.records.reloadChanged(p.vfs, nullptr, validate).empty());
    CHECK(attempts == 0);
    CHECK_FALSE(p.records.lastIssues().empty());
    REQUIRE(p.records.find<Item>("sword") == original);
    p.write("data/items/a.json", R"({"sword":{"price":0},"new":{}})");
    CHECK(p.records.reloadChanged(p.vfs, nullptr, validate).empty());
    CHECK(p.records.reloadChanged(p.vfs, nullptr, validate).empty());
    CHECK(attempts == 1);
    REQUIRE(p.records.lastIssues().size() == 1);
    CHECK(p.records.lastIssues()[0].message == "sword is missing or free");
    REQUIRE(p.records.find<Item>("sword") == original);
    CHECK(original->price == 9);
    CHECK_FALSE(p.records.find<Item>("new"));
    p.write("data/items/a.json", R"({"sword":{"price":12},"new":{}})");
    CHECK(p.records.reloadChanged(p.vfs, nullptr, validate).size() == 1);
    CHECK(attempts == 2);
    CHECK(p.records.lastIssues().empty());
    REQUIRE(p.records.find<Item>("sword"));
    CHECK(p.records.find<Item>("sword")->price == 12);
    CHECK(p.records.find<Item>("new"));
}
