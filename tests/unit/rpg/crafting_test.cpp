#include "rpg/items/crafting.hpp"
#include "rpg/project_runtime.hpp"
#include "rpg/records.hpp"
#include "rpg/shops/shops.hpp"
#include "rpg/state/world_state.hpp"
#include "sim/assets/vfs.hpp"

#include <doctest/doctest.h>
#include <filesystem>
#include <limits>
#include <ostream>

namespace {
using namespace obskur;
using namespace obskur::rpg;

struct Marsh {
    assets::Vfs vfs;
    data::Records records;
    ProjectRuntime runtime;
    Marsh() {
        REQUIRE(vfs.mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/crafting"));
        registerRecords(records);
        REQUIRE(records.load(vfs).empty());
        std::string why;
        auto project = ProjectRuntime::build({.crafting = true}, records, why);
        REQUIRE_MESSAGE(project, why);
        runtime = std::move(*project);
    }
};

TEST_CASE("crafting stages all inputs and outputs, including partial stacks and quick slots") {
    Marsh m;
    const auto& rules = *m.runtime.crafting;
    const auto& items = *m.runtime.items;
    Inventory bag(2);
    REQUIRE(bag.add(items, "reed", 3) == 0);
    auto before = bag.toJson();
    CHECK(rules.craft(bag, "absent") == Exchange::Invalid);
    CHECK(rules.craft(bag, "weave") == Exchange::Missing);
    CHECK(bag.toJson() == before);
    REQUIRE(bag.add(items, "flax", 2) == 0);
    before = bag.toJson();
    CHECK(rules.craft(bag, "weave") == Exchange::NoRoom);
    CHECK(bag.toJson() == before);
    REQUIRE(bag.remove("reed", 1) == 1);
    CHECK(rules.craft(bag, "weave") == Exchange::Applied);
    CHECK(bag.count("basket") == 1);
    CHECK(bag.count("flax") == 1);
    CHECK(bag.count("reed") == 0);

    ItemDef herb, knife;
    herb.id = "herb";
    herb.use = "event scent";
    knife.id = "knife";
    auto library = ItemLibrary::build(std::vector{herb, knife}, {});
    REQUIRE(library);
    Inventory small(1);
    REQUIRE(small.add(*library, "herb") == 0);
    REQUIRE(small.assignQuick(*library, 0, "herb"));
    const auto inputs = std::vector<ItemStack>{{"herb", 1}};
    const auto original = small.toJson();
    CHECK(exchangeItems(small, *library, {}, {}) == Exchange::Invalid);
    CHECK(exchangeItems(small, *library, inputs,
                        std::vector<ItemStack>{{"knife", 1}, {"herb", 1}}) == Exchange::NoRoom);
    CHECK(exchangeItems(small, *library, inputs,
                        std::vector<ItemStack>{{"knife", 1}, {"lost", 1}}) == Exchange::Invalid);
    CHECK(exchangeItems(small, *library, std::vector<ItemStack>{{"herb", 0}}, {}) ==
          Exchange::Invalid);
    CHECK(small.toJson() == original);
    CHECK(small.quickSlots()[0] == "herb");
    CHECK(exchangeItems(small, *library, inputs, std::vector<ItemStack>{{"knife", 1}}) ==
          Exchange::Applied);
    CHECK(small.quickSlots()[0].empty());
}

TEST_CASE("gathering commits the next day only with a complete grant and survives reload") {
    Marsh m;
    const auto& rules = *m.runtime.crafting;
    WorldState world;
    Inventory full(0), bag(2);
    CHECK_FALSE(Crafting::hasState(world));
    CHECK(rules.gather(bag, world, "unknown") == Gather::Unknown);
    CHECK(rules.gather(full, world, "west_bank") == Gather::NoRoom);
    CHECK_FALSE(Crafting::hasState(world));
    CHECK(rules.gather(bag, world, "west_bank") == Gather::Harvested);
    CHECK(Crafting::hasState(world));
    CHECK(rules.gather(bag, world, "west_bank") == Gather::Depleted);
    CHECK(rules.gather(bag, world, "towpath") == Gather::Harvested);
    WorldState next;
    REQUIRE(next.fromJson(world.toJson()));
    CHECK(rules.compatible(next));
    next.add("clock.day");
    CHECK(rules.gather(bag, next, "west_bank") == Gather::Depleted);
    CHECK(rules.gather(bag, next, "towpath") == Gather::Harvested);
    CHECK(bag.count("reed") == 2);
    next.add("clock.day");
    CHECK(rules.gather(bag, next, "west_bank") == Gather::Harvested);
    CHECK(bag.count("reed") == 4);

    const auto original = bag.toJson();
    next.set("clock.day", std::numeric_limits<std::int64_t>::max());
    CHECK(rules.gather(bag, next, "west_bank") == Gather::InvalidState);
    next.set("clock.day", std::int64_t{-1});
    CHECK_FALSE(rules.compatible(next));
    CHECK(rules.gather(bag, next, "west_bank") == Gather::InvalidState);
    next.set("clock.day", std::int64_t{3});
    next.set("modules.crafting.ready.west_bank", false);
    CHECK_FALSE(rules.compatible(next));
    CHECK(rules.gather(bag, next, "west_bank") == Gather::InvalidState);
    next.set("modules.crafting.ready.west_bank", std::int64_t{3});
    next.set("modules.crafting.ready.unknown", std::int64_t{3});
    CHECK_FALSE(rules.compatible(next));
    CHECK(bag.toJson() == original);
}

TEST_CASE("merchant price modifiers and stock changes share atomic inventory exchange") {
    Marsh m;
    WorldState world;
    ShopDef shop = *m.records.find<ShopDef>("weaver");
    const auto& items = *m.runtime.items;
    ShopService service{shop, items, world};
    Inventory bag(1);
    CHECK(service.price("basket", true) == 20);
    world.setFlag("marsh.market_day", true);
    CHECK(service.price("basket", true) == 16);
    CHECK(service.price("basket", false) == 8);
    const auto untouched = world.toJson();
    CHECK(service.trade(bag, "basket", 1, true) == Trade::NotEnoughMoney);
    REQUIRE(bag.add(items, "silver", 50) == 0);
    CHECK(service.trade(bag, "basket", 2, true) == Trade::NoRoom);
    CHECK(service.trade(bag, "basket", 1, false) == Trade::OutOfStock);
    CHECK(world.toJson() == untouched);
    CHECK(bag.count("silver") == 50);
    CHECK(service.trade(bag, "basket", 1, true) == Trade::Bought);
    CHECK(bag.count("silver") == 34);
    CHECK(service.trade(bag, "basket", 1, false) == Trade::Sold);
    CHECK(bag.count("silver") == 42);
    shop.buy = 0;
    CHECK(service.trade(bag, "basket", 1, true) == Trade::Bought);
    CHECK(bag.count("silver") == 42);
    for (double invalid : {0., -1., std::numeric_limits<double>::infinity()}) {
        shop.priceFactor = invalid;
        CHECK(service.price("basket", false) == -1);
        CHECK(service.trade(bag, "basket", 1, false) == Trade::Invalid);
    }
    shop.priceFlag.clear();
    shop.priceFactor = 0.5;
    CHECK_FALSE(validPriceModifier(shop));
    CHECK(bag.count("basket") == 1);
}
} // namespace
