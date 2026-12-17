#include "rpg/shops/shops.hpp"
#include "rpg/state/world_state.hpp"
#include <doctest/doctest.h>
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
