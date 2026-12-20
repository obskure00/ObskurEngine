#include "rpg/shops/shops.hpp"
#include "rpg/state/world_state.hpp"
#include <cstdint>
#include <doctest/doctest.h>
#include <limits>
using namespace obskur::rpg;
TEST_CASE("shops reject partial purchases and remember stock across saves") {
    ItemDef gold, potion;
    gold.id = "gold";
    gold.category = "currency";
    potion.id = "potion";
    potion.stackSize = 1;
    potion.value = 10;
    auto items = ItemLibrary::build(std::vector{gold, potion}, {});
    REQUIRE(items);
    ShopDef shop{"inn", "potion x2 restock 1d"};
    WorldState world;
    ShopService service{shop, *items, world};
    Inventory bag(1);
    CHECK(service.trade(bag, "potion", 1, true) == Trade::NotEnoughMoney);
    bag.add(*items, "gold", 40);
    CHECK(service.trade(bag, "potion", 2, true) == Trade::NoRoom);
    CHECK(bag.count("gold") == 40);
    CHECK(service.trade(bag, "potion", 1, true) == Trade::Bought);
    CHECK(bag.count("gold") == 30);
    WorldState copy;
    REQUIRE(copy.fromJson(world.toJson()));
    ShopService loaded{shop, *items, copy};
    auto lines = parseStock(shop.stock);
    REQUIRE(lines);
    CHECK(loaded.stock(lines->front()) == 1);
    CHECK(loaded.trade(bag, "potion", 2, true) == Trade::OutOfStock);
    copy.add("clock.day");
    CHECK(loaded.stock(lines->front()) == 2);
    CHECK(loaded.trade(bag, "potion", 1, false) == Trade::Sold);
    CHECK(bag.count("gold") == 35);
    CHECK(bag.count("potion") == 0);
}
TEST_CASE("NPC schedule boundaries include midnight") {
    const auto schedule = "6-18 market work, 18-6 inn sleep";
    for (int h : {0, 5, 6, 17, 18, 23}) {
        auto at = appointment(schedule, h);
        REQUIRE(at);
        CHECK(at->spawn == ((h >= 6 && h < 18) ? "market" : "inn"));
    }
    CHECK_FALSE(parseStock("potion x-2"));
}

TEST_CASE("a sale that would overflow the purse leaves the item and stock in place") {
    ItemDef gold, potion;
    gold.id = "gold";
    gold.category = "currency";
    potion.id = "potion";
    potion.value = 10;
    auto items = ItemLibrary::build(std::vector{gold, potion}, {});
    REQUIRE(items);
    ShopDef shop{"inn", "potion x2"};
    WorldState world;
    ShopService service{shop, *items, world};
    Inventory bag;
    REQUIRE(bag.fromJson(R"({"slots":[["potion",1]],"purse":{"gold":9223372036854775803}})"));
    const auto before = bag.toJson();
    const auto lines = parseStock(shop.stock);
    REQUIRE(lines);
    REQUIRE(service.stock(lines->front()) == 2);
    CHECK(service.trade(bag, "potion", 1, false) == Trade::NoRoom);
    CHECK(service.stock(lines->front()) == 2);
    CHECK(bag.toJson() == before);
    REQUIRE(bag.remove("gold", 1) == 1);
    CHECK(service.trade(bag, "potion", 1, false) == Trade::Sold);
    CHECK(service.stock(lines->front()) == 3);
    CHECK(bag.count("potion") == 0);
    CHECK(bag.purse().at("gold") == std::numeric_limits<std::int64_t>::max());
}

TEST_CASE("shop stock and restock dates stay in range at world state limits") {
    ItemDef gold, potion;
    gold.id = "gold";
    gold.category = "currency";
    potion.id = "potion";
    potion.value = 10;
    const auto items = ItemLibrary::build(std::vector{gold, potion}, {});
    REQUIRE(items);
    const ShopDef shop{"inn", "potion x2 restock 1d"};
    WorldState world;
    ShopService service{shop, *items, world};
    const auto lines = parseStock(shop.stock);
    REQUIRE(lines);
    const auto& line = lines->front();
    world.set("shop.inn.potion", std::numeric_limits<std::int64_t>::max());
    world.set("shop.inn.potion.day", std::numeric_limits<std::int64_t>::max());
    world.set("clock.day", std::numeric_limits<std::int64_t>::min());
    CHECK(service.stock(line) == std::numeric_limits<int>::max());
    Inventory bag;
    REQUIRE(bag.add(*items, "potion", 1) == 0);
    CHECK(service.trade(bag, "potion", 1, false) == Trade::NoRoom);
    CHECK(bag.count("potion") == 1);
    CHECK(bag.count("gold") == 0);
    world.set("shop.inn.potion", std::int64_t{-3});
    CHECK(service.stock(line) == 0);
    world.set("shop.inn.potion.day", std::numeric_limits<std::int64_t>::min());
    world.set("clock.day", std::numeric_limits<std::int64_t>::max());
    CHECK(service.stock(line) == 2);
}
