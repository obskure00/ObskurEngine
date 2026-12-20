// Items, inventories, loot, chests and pickups (roadmap M12.4).

#include "rpg/items/items.hpp"
#include "rpg/state/world_state.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <cstdint>
#include <limits>
#include <memory>
#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

using namespace obskur;
using rpg::Inventory;
using rpg::ItemDef;
using rpg::ItemLibrary;
using rpg::ItemStack;
using rpg::LootTableDef;

namespace {

ItemDef item(std::string id, int stackSize = 99, std::string category = "misc",
             std::string use = {}) {
    ItemDef d;
    d.id = std::move(id);
    d.stackSize = stackSize;
    d.category = std::move(category);
    d.use = std::move(use);
    return d;
}

LootTableDef table(std::string id, int rolls, std::string entries, std::string guaranteed = {}) {
    LootTableDef t;
    t.id = std::move(id);
    t.rolls = rolls;
    t.entries = std::move(entries);
    t.guaranteed = std::move(guaranteed);
    return t;
}

std::shared_ptr<const ItemLibrary> library() {
    const std::vector<ItemDef> items = {
        item("potion", 10, "consumable", "heal hp 30; event drank"),
        item("sword", 1, "equipment"),
        item("gold", 99, "currency"),
        item("ruby"),
        item("emerald"),
    };
    const std::vector<LootTableDef> tables = {
        table("gems", 1, "ruby w1, emerald w1"),
        table("chest", 3, "potion w3 x1-2, gold w5 x5-20, table:gems w2 L3-99, nothing w2",
              "gold x10"),
    };
    std::vector<std::string> errors;
    auto lib = ItemLibrary::build(items, tables, nullptr, nullptr, &errors);
    REQUIRE_MESSAGE(lib, (errors.empty() ? std::string() : errors.front()));
    return std::make_shared<const ItemLibrary>(std::move(*lib));
}

} // namespace

TEST_CASE("inventories stack up to the stack size, then take free slots") {
    const auto lib = library();
    Inventory inv(3);
    CHECK(inv.add(*lib, "potion", 7) == 0);
    CHECK(inv.add(*lib, "potion", 7) == 0); // fills the first stack to 10, then a new one
    CHECK(inv.slots() == std::vector<ItemStack>{{"potion", 10}, {"potion", 4}});
    CHECK(inv.add(*lib, "sword", 2) == 1); // swords do not stack; one slot left
    CHECK(inv.slots().size() == 3);
    CHECK(inv.add(*lib, "potion", 8) == 2); // only the second stack has room
    CHECK(inv.count("potion") == 20);
    CHECK_FALSE(inv.fits(*lib, "ruby"));
    CHECK(inv.fits(*lib, "gold", 1000000)); // currency has no limit and no slot
    CHECK(inv.add(*lib, "gold", 1000000) == 0);
    CHECK(inv.count("gold") == 1000000);
    CHECK(inv.slots().size() == 3);
    CHECK(inv.add(*lib, "nothing", 1) == 1); // unknown

    // Removing takes from the last stacks first and frees empty slots.
    CHECK(inv.remove("potion", 12) == 12);
    CHECK(inv.slots() == std::vector<ItemStack>{{"potion", 8}, {"sword", 1}});
    CHECK(inv.remove("sword", 5) == 1);
    CHECK(inv.remove("gold", 400) == 400);
    CHECK(inv.count("gold") == 999600);

    Inventory back;
    REQUIRE(back.fromJson(inv.toJson()));
    CHECK(back.slots() == inv.slots());
    CHECK(back.purse() == inv.purse());
    CHECK(back.capacity() == 3);
    CHECK_FALSE(back.fromJson("[]"));
}

TEST_CASE("using an item runs its steps and spends one") {
    const auto lib = library();
    std::vector<rpg::StatDef> defs(1);
    defs[0].id = "hp";
    defs[0].value = 100;
    defs[0].resource = true;
    auto sheet = std::make_shared<const rpg::StatSheet>(*rpg::StatSheet::build(defs));
    rpg::StatBlock stats(sheet);
    stats.damage("hp", 50);
    Inventory inv;
    inv.add(*lib, "potion", 2);
    std::vector<std::string> events;
    CHECK(rpg::useItem(*lib, inv, "potion", &stats, nullptr, &events));
    CHECK(stats.current("hp") == 80.0);
    CHECK(events == std::vector<std::string>{"drank"});
    CHECK(inv.count("potion") == 1);
    inv.add(*lib, "ruby");
    CHECK_FALSE(rpg::useItem(*lib, inv, "ruby", &stats, nullptr)); // no use
    CHECK(inv.count("ruby") == 1);
    inv.remove("potion");
    CHECK_FALSE(rpg::useItem(*lib, inv, "potion", &stats, nullptr)); // none left
}

TEST_CASE("loot rolls are the same for the same seed, respect levels and nest") {
    const auto lib = library();
    const auto rollAt = [&](std::uint64_t seed, int level) {
        Rng rng(seed);
        return lib->roll("chest", rng, level);
    };
    const auto a = rollAt(42, 5);
    CHECK(a == rollAt(42, 5));
    REQUIRE_FALSE(a.empty());
    CHECK(a.front().item == "gold"); // the guaranteed drop comes first
    CHECK(a.front().count >= 10);

    // Over many seeds: gems only from level 3, every count within its range.
    bool gemsLow = false;
    bool gemsHigh = false;
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        for (const int level : {1, 5}) {
            for (const ItemStack& s : rollAt(seed, level)) {
                const bool gem = s.item == "ruby" || s.item == "emerald";
                (level == 1 ? gemsLow : gemsHigh) |= gem;
                if (s.item == "potion") CHECK((s.count >= 1 && s.count <= 6));
                if (s.item == "gold") CHECK((s.count >= 10 && s.count <= 70));
            }
        }
    }
    CHECK_FALSE(gemsLow);
    CHECK(gemsHigh);

    // A fixed seed gives fixed loot: this list is the contract for every platform.
    Rng rng(7);
    const auto fixed = lib->roll("chest", rng, 5);
    Rng again(7);
    CHECK(fixed == lib->roll("chest", again, 5));
    CHECK(fixed == std::vector<ItemStack>{{"gold", 10}, {"potion", 3}});
}

TEST_CASE("item libraries reject bad uses, entries, references and loops") {
    std::vector<ItemDef> items = {item("a", 1, "x", "heal 30"), item("b", 0),
                                  item("c", 5, "x", "status")};
    std::vector<LootTableDef> tables = {table("t1", 1, "a w2, zzz w1, table:t2 w1"),
                                        table("t2", 1, "table:t1 w1"),
                                        table("t3", 1, "a q3", "b x2-1")};
    std::vector<std::string> errors;
    CHECK_FALSE(ItemLibrary::build(items, tables, nullptr, nullptr, &errors));
    CHECK(errors == std::vector<std::string>{
                        "a: use 'heal 30' is not heal/damage <stat> <n>, status <id>, cure <tag> "
                        "or event <name>",
                        "b: stackSize must be 1 or more",
                        "c: use 'status' is not heal/damage <stat> <n>, status <id>, cure <tag> "
                        "or event <name>",
                        "t3: 'q3' in 'a q3' is not w<weight>, x<count> or L<levels>",
                        "t3: 'x2-1' in 'b x2-1' is not w<weight>, x<count> or L<levels>",
                        "t1: zzz is not an item",
                        "t1: rolls itself through other tables",
                        "t2: rolls itself through other tables",
                    });
    std::vector<ItemStack> stacks;
    CHECK(rpg::parseStacks("potion x2, gold x50, ruby", stacks));
    CHECK(stacks == std::vector<ItemStack>{{"potion", 2}, {"gold", 50}, {"ruby", 1}});
    std::string why;
    CHECK_FALSE(rpg::parseStacks("potion x1-3", stacks, &why));
}

TEST_CASE("a chest gives its contents once, and stays open through world-state deltas") {
    const auto lib = library();
    rpg::WorldState world;
    const auto setUp = [&](scene::Scene& s, entt::entity& hero, entt::entity& chest) {
        s.setMap(world::TileMap({.size = {16, 16}}));
        hero = s.spawn({100.0f, 100.0f, 0.0f});
        s.registry().emplace<Inventory>(hero, Inventory(2));
        s.registry().emplace<rpg::PlayerController>(hero);
        chest = s.spawn({100.0f, 108.0f, 0.0f});
        s.registry().emplace<scene::PersistentId>(chest, scene::PersistentId{9, 4});
        rpg::Chest c;
        c.items = "potion x3, sword x2, gold x25";
        c.loot = "gems";
        s.registry().emplace<rpg::Chest>(chest, c);
        s.registry().emplace<rpg::Interactable>(chest, rpg::Interactable{});
    };
    scene::Scene s;
    entt::entity hero = entt::null;
    entt::entity chest = entt::null;
    setUp(s, hero, chest);
    rpg::ItemSystems systems(s, lib, &world);
    std::vector<std::size_t> opened;
    struct Sink {
        std::vector<std::size_t>* out;
        void on(const rpg::ChestOpened& o) { out->push_back(o.items.size()); }
    } sink{&opened};
    s.events().sink<rpg::ChestOpened>().connect<&Sink::on>(sink);

    s.events().enqueue(rpg::Interacted{.actor = hero, .target = chest, .kind = "use"});
    s.step(1.0f / 60.0f); // the interaction arrives
    s.step(1.0f / 60.0f); // the chest opens
    CHECK(opened == std::vector<std::size_t>{4}); // potion, sword, gold and one gem
    auto& inv = s.registry().get<Inventory>(hero);
    CHECK(inv.count("potion") == 3);
    CHECK(inv.count("sword") == 1); // two slots: the second sword and the gem pop out
    CHECK(inv.count("gold") == 25);
    CHECK(s.registry().view<rpg::Pickup>().size() == 2);
    CHECK(s.registry().get<rpg::Chest>(chest).opened);
    CHECK_FALSE(s.registry().get<rpg::Interactable>(chest).enabled);

    // Opening it again gives nothing.
    s.events().enqueue(rpg::Interacted{.actor = hero, .target = chest, .kind = "use"});
    s.step(1.0f / 60.0f);
    s.step(1.0f / 60.0f);
    CHECK(opened.size() == 1);

    // The map loads again from the saved world: the chest is still open.
    rpg::WorldState restored;
    REQUIRE(restored.fromJson(world.toJson()));
    scene::Scene again;
    entt::entity hero2 = entt::null;
    entt::entity chest2 = entt::null;
    setUp(again, hero2, chest2);
    CHECK_FALSE(again.registry().get<rpg::Chest>(chest2).opened);
    CHECK(restored.applyDelta(again, 9) == 1);
    CHECK(again.registry().get<rpg::Chest>(chest2).opened);
    rpg::ItemSystems systems2(again, lib, &restored);
    again.events().enqueue(rpg::Interacted{.actor = hero2, .target = chest2, .kind = "use"});
    again.step(1.0f / 60.0f);
    again.step(1.0f / 60.0f);
    CHECK(again.registry().get<Inventory>(hero2).count("potion") == 0);
    CHECK_FALSE(again.registry().get<rpg::Interactable>(chest2).enabled);
}

TEST_CASE("pickups pop out, land, fly to a collector in reach and are collected") {
    const auto lib = library();
    scene::Scene s;
    s.setMap(world::TileMap({.size = {16, 16}}));
    rpg::ItemSystems systems(s, lib);
    Rng rng(3);
    const entt::entity drop = rpg::spawnPickup(s, {100.0f, 100.0f, 0.0f}, {"potion", 2}, rng);
    bool rose = false;
    for (int i = 0; i < 120 && !s.registry().get<rpg::Pickup>(drop).landed; ++i) {
        s.step(1.0f / 60.0f);
        rose |= s.registry().get<scene::Transform>(drop).z > 4.0f;
    }
    CHECK(rose);
    REQUIRE(s.registry().get<rpg::Pickup>(drop).landed);
    CHECK(s.registry().get<scene::Transform>(drop).z == 0.0f);

    // A collector on the cliff above is out of reach; one nearby on the ground pulls it in.
    const auto& at = s.registry().get<scene::Transform>(drop);
    const entt::entity high = s.spawn({at.x + 10.0f, at.y, 32.0f});
    s.registry().emplace<Inventory>(high);
    s.registry().emplace<rpg::PlayerController>(high);
    s.step(1.0f / 60.0f);
    s.step(1.0f / 60.0f);
    CHECK(s.registry().valid(drop));
    const entt::entity hero = s.spawn({at.x + 20.0f, at.y, 0.0f});
    s.registry().emplace<Inventory>(hero);
    s.registry().emplace<rpg::PlayerController>(hero);
    std::vector<int> got;
    struct Sink {
        std::vector<int>* out;
        void on(const rpg::PickedUp& p) { out->push_back(p.count); }
    } sink{&got};
    s.events().sink<rpg::PickedUp>().connect<&Sink::on>(sink);
    for (int i = 0; i < 30 && s.registry().valid(drop); ++i) s.step(1.0f / 60.0f);
    CHECK_FALSE(s.registry().valid(drop));
    CHECK(got == std::vector<int>{2});
    CHECK(s.registry().get<Inventory>(hero).count("potion") == 2);
    CHECK(s.registry().get<Inventory>(high).count("potion") == 0);
}

TEST_CASE("inventory decode is transactional and checks counts before narrowing") {
    const auto lib = library();
    Inventory bag(3);
    REQUIRE(bag.add(*lib, "potion", 1) == 0);
    REQUIRE(bag.add(*lib, "gold", 40) == 0);
    const auto original = bag.toJson();
    for (const auto* text :
         {R"({"slots":[],"capacity":"bad"})", R"({"slots":[],"capacity":true})",
          R"({"slots":[],"capacity":-1})", R"({"slots":[],"capacity":4294967299})",
          R"({"slots":[["potion",1]],"capacity":0})", R"({"slots":[["",1]]})",
          R"({"slots":[["potion",0]]})", R"({"slots":[["potion",-3]]})",
          R"({"slots":[["potion",4294967298]]})", R"({"slots":[["potion",true]]})",
          R"({"slots":[],"purse":[]})", R"({"slots":[],"purse":{"":1}})",
          R"({"slots":[],"purse":{"gold":0}})", R"({"slots":[],"purse":{"gold":-1}})",
          R"({"slots":[],"purse":{"gold":9223372036854775808}})",
          R"({"slots":[["gold",1]],"purse":{"gold":1}})"}) {
        CAPTURE(std::string(text));
        std::string error;
        bool accepted = true;
        CHECK_NOTHROW(accepted = bag.fromJson(text, &error));
        CHECK_FALSE(accepted);
        CHECK_FALSE(error.empty());
        CHECK(bag.toJson() == original);
        REQUIRE(bag.fromJson(original));
    }
    REQUIRE(bag.fromJson(R"({"slots":[["potion",1],["potion",2]]})"));
    CHECK(bag.capacity() == 3);
    CHECK(bag.count("potion") == 3);
    CHECK(bag.purse().empty());
    REQUIRE(bag.fromJson(R"({"slots":[],"capacity":0})"));
    CHECK(bag.capacity() == 0);
}

TEST_CASE("inventory counts saturate and currency returns any excess that cannot fit") {
    const auto lib = library();
    Inventory bag;
    REQUIRE(bag.fromJson(
        R"({"slots":[["ruby",2147483647],["ruby",3]],"purse":{"gold":9223372036854775806}})"));
    CHECK(bag.count("ruby") == std::numeric_limits<int>::max());
    CHECK(bag.remove("ruby", 4) == 4);
    CHECK(bag.count("ruby") == std::numeric_limits<int>::max() - 1);
    CHECK(bag.count("gold") == std::numeric_limits<int>::max());
    CHECK_FALSE(bag.fits(*lib, "gold", 2));
    CHECK(bag.fits(*lib, "gold", 1));
    CHECK(bag.add(*lib, "gold", 2) == 1);
    CHECK(bag.purse().at("gold") == std::numeric_limits<std::int64_t>::max());
    CHECK(bag.add(*lib, "gold", 1) == 1);
    CHECK(bag.remove("gold", 7) == 7);
    CHECK(bag.add(*lib, "gold", 7) == 0);
    Inventory copy;
    REQUIRE(copy.fromJson(bag.toJson()));
    CHECK(copy.toJson() == bag.toJson());
}

TEST_CASE("inventory capacity cannot strand occupied slots across a save") {
    const auto lib = library();
    Inventory bag(-1);
    CHECK(bag.capacity() == 0);
    bag.setCapacity(3);
    REQUIRE(bag.add(*lib, "sword", 2) == 0);
    bag.setCapacity(1);
    CHECK(bag.capacity() == 2);
    CHECK_FALSE(bag.fits(*lib, "sword"));
    Inventory copy;
    REQUIRE(copy.fromJson(bag.toJson()));
    CHECK(copy.count("sword") == 2);
    CHECK(copy.remove("sword", 2) == 2);
    copy.setCapacity(-1);
    CHECK(copy.capacity() == 0);
}

TEST_CASE("quick slots follow item IDs across packing, exchanges and save/load") {
    const auto lib = library();
    Inventory inv(5);
    CHECK_FALSE(inv.assignQuick(*lib, 0, "potion"));
    inv.add(*lib, "potion", 12);
    inv.add(*lib, "gold", 15);
    inv.add(*lib, "ruby");
    const auto legacy = inv.toJson();
    CHECK(legacy.find("quick") == std::string::npos);
    REQUIRE(inv.assignQuick(*lib, 0, "potion"));
    REQUIRE(inv.assignQuick(*lib, 1, inv.slots()[0].item));
    const auto before = inv.toJson();
    CHECK_FALSE(inv.assignQuick(*lib, 2, "potion"));
    CHECK_FALSE(inv.assignQuick(*lib, 1, "ruby"));
    CHECK_FALSE(inv.assignQuick(*lib, 0, "gold"));
    CHECK_FALSE(inv.assignQuick(*lib, 0, "missing"));
    CHECK_FALSE(inv.swapStacks(0, 0));
    CHECK_FALSE(inv.swapStacks(0, 3));
    CHECK_FALSE(inv.swapStacks(5, 1));
    CHECK(inv.toJson() == before);

    REQUIRE(inv.swapStacks(0, 2));
    CHECK(inv.slots()[0].item == "ruby");
    CHECK(inv.slots()[2].count == 10);
    Inventory loaded;
    REQUIRE(loaded.fromJson(inv.toJson()));
    CHECK(loaded.toJson() == inv.toJson());
    CHECK(loaded.remove(loaded.slots()[2].item, 11) == 11);
    CHECK(loaded.quickSlots()[0] == "potion");
    CHECK(loaded.assignQuick(*lib, 0, ""));
    CHECK(loaded.quickSlots()[0].empty());
    CHECK(loaded.quickSlots()[1] == "potion");
    CHECK(loaded.remove(loaded.slots()[1].item, 1) == 1);
    CHECK(loaded.quickSlots()[1].empty());
    CHECK(loaded.count("gold") == 15);
    CHECK(loaded.count("ruby") == 1);
    REQUIRE(inv.fromJson(legacy));
    CHECK(inv.quickSlots()[0].empty());
    CHECK(inv.quickSlots()[1].empty());
}

TEST_CASE("malformed and dangling quick slots leave the current inventory untouched") {
    auto lib = library();
    Inventory inv;
    inv.add(*lib, "potion");
    REQUIRE(inv.assignQuick(*lib, 1, "potion"));
    auto before = inv.toJson();
    for (const std::string bad : {"null", "{}", R"(["potion"])", R"(["","",1])", R"([0,""])",
                                  R"(["","missing"])", R"(["gold",""])"}) {
        std::string error;
        CHECK_FALSE(inv.fromJson(
            R"({"slots":[["potion",1]],"capacity":2,"purse":{"gold":1},"quick":)" + bad + "}",
            &error));
        CHECK(error.find("quick") != std::string::npos);
        CHECK(inv.toJson() == before);
    }
}
