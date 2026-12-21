#pragma once
// M14.5. Stock is data, remaining quantities and restock epochs are world keys.
#include "rpg/items/items.hpp"
#include <optional>
namespace obskur::rpg {
struct ShopDef {
    std::string id, stock;
    std::string currency = "gold";
    double buy = 1, sell = 0.5;
    std::string priceFlag{};
    double priceFactor = 1;
};
OBSKUR_RECORD(ShopDef, id, stock, currency, buy, sell, priceFlag, priceFactor)
bool validPriceModifier(const ShopDef& shop);
struct Stock {
    std::string item, flag;
    int count = 1, days = 0;
    bool visit = false;
};
std::optional<std::vector<Stock>> parseStock(std::string_view text);
enum class Trade { Bought, Sold, Invalid, NotEnoughMoney, OutOfStock, NoRoom };
struct ItemBought {
    std::string shop, item;
    int count;
};
struct ItemSold {
    std::string shop, item;
    int count;
};
struct ShopService {
    const ShopDef& shop;
    const ItemLibrary& items;
    WorldState& world;
    int price(std::string_view item, bool buying) const;
    int stock(const Stock& line) const;
    Trade trade(Inventory& inventory, std::string_view item, int quantity, bool buying) const;
};
struct Appointment {
    int begin = 0, end = 0;
    std::string spawn, activity;
};
std::optional<Appointment> appointment(std::string_view schedule, int hour);
} // namespace obskur::rpg
