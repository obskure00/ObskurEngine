#include "rpg/shops/shops.hpp"
#include "rpg/state/world_state.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
namespace obskur::rpg {
std::optional<Appointment> appointment(std::string_view schedule, int hour) {
    std::istringstream rows{std::string(schedule)};
    for (std::string row; std::getline(rows, row, ',');) {
        std::istringstream in(row);
        Appointment a;
        char dash;
        if (!(in >> a.begin >> dash >> a.end >> a.spawn >> a.activity) || dash != '-' ||
            a.begin < 0 || a.begin > 23 || a.end < 0 || a.end > 24)
            continue;
        if (a.begin < a.end ? (hour >= a.begin && hour < a.end) : (hour >= a.begin || hour < a.end))
            return a;
    }
    return {};
}
std::optional<std::vector<Stock>> parseStock(std::string_view text) {
    std::vector<Stock> result;
    std::istringstream rows{std::string(text)};
    for (std::string row; std::getline(rows, row, ',');) {
        Stock line;
        std::istringstream in(row);
        if (!(in >> line.item) ||
            std::ranges::any_of(result, [&](auto& l) { return l.item == line.item; }))
            return {};
        for (std::string token; in >> token;) {
            if (token.starts_with("x")) {
                std::istringstream n(token.substr(1));
                if (!(n >> line.count) || line.count < 1 || !n.eof()) return {};
            } else if (token == "if") {
                if (!(in >> token) || !token.starts_with("flag:") || token.size() == 5) return {};
                line.flag = token.substr(5);
            } else if (token == "restock") {
                if (!(in >> token)) return {};
                if (token == "visit")
                    line.visit = true;
                else if (token != "never") {
                    std::istringstream n(token);
                    char d;
                    if (!(n >> line.days >> d) || line.days < 1 || d != 'd' ||
                        n.peek() != std::char_traits<char>::eof())
                        return {};
                }
            } else
                return {};
        }
        result.push_back(line);
    }
    return result;
}
int ShopService::price(std::string_view item, bool buying) const {
    auto* def = items.item(item);
    if (!def || def->currency) return -1;
    double cost = std::round(def->def.value * (buying ? shop.buy : shop.sell));
    return cost >= 0 && cost <= std::numeric_limits<int>::max() ? int(cost) : -1;
}
int ShopService::stock(const Stock& line) const {
    if (!line.flag.empty() && !world.flag(line.flag)) return 0;
    auto key = "shop." + shop.id + "." + line.item;
    const auto day = world.integer("clock.day"), visit = world.integer("clock.visit");
    const auto lastDay = world.integer(key + ".day");
    const bool restock = line.days > 0 &&
                         lastDay <= std::numeric_limits<std::int64_t>::max() - line.days &&
                         day >= lastDay + line.days;
    if (!world.get(key) || restock || (line.visit && visit != world.integer(key + ".visit"))) {
        world.set(key, std::int64_t(line.count));
        world.set(key + ".day", day);
        world.set(key + ".visit", visit);
    }
    return static_cast<int>(
        std::clamp<std::int64_t>(world.integer(key), 0, std::numeric_limits<int>::max()));
}
Trade ShopService::trade(Inventory& inventory, std::string_view item, int quantity,
                         bool buying) const {
    const int unit = price(item, buying);
    const auto* money = items.item(shop.currency);
    auto lines = parseStock(shop.stock);
    if (!lines || quantity <= 0 || unit < 0 || !money || !money->currency ||
        std::int64_t(unit) * quantity > std::numeric_limits<int>::max())
        return Trade::Invalid;
    const int cost = unit * quantity;
    auto it = std::ranges::find(*lines, item, &Stock::item);
    const int left = it == lines->end() ? 0 : stock(*it);
    if (buying) {
        if (left < quantity) return Trade::OutOfStock;
        if (!inventory.has(shop.currency, cost)) return Trade::NotEnoughMoney;
        if (!inventory.fits(items, item, quantity)) return Trade::NoRoom;
        inventory.remove(shop.currency, cost);
        inventory.add(items, item, quantity);
    } else {
        if (!inventory.has(item, quantity)) return Trade::OutOfStock;
        if (left > std::numeric_limits<int>::max() - quantity ||
            !inventory.fits(items, shop.currency, cost))
            return Trade::NoRoom;
        inventory.remove(item, quantity);
        inventory.add(items, shop.currency, cost);
    }
    if (it != lines->end() && (it->flag.empty() || world.flag(it->flag)))
        world.set("shop." + shop.id + "." + it->item,
                  std::int64_t(left) + (buying ? -quantity : quantity));
    return buying ? Trade::Bought : Trade::Sold;
}
} // namespace obskur::rpg
