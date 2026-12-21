#include "rpg/items/crafting.hpp"

#include "rpg/state/world_state.hpp"

#include <charconv>
#include <cmath>
#include <limits>
#include <set>
#include <sstream>

namespace obskur::rpg {
namespace {
// Use the familiar "herb x2, vial" notation. Recipes require exact amounts,
// so reject loot ranges, repeated rows and level qualifiers.
bool stacks(const ItemLibrary& items, const std::string& text, std::vector<ItemStack>& out,
            std::string& why) {
    std::istringstream rows(text);
    std::set<std::string> used;
    why = "expected item or item x<count>";
    if (text.empty() || text.back() == ',') return false;
    for (std::string row; std::getline(rows, row, ',');) {
        std::istringstream fields(row);
        ItemStack stack{"", 1};
        if (!(fields >> stack.item)) return false;
        if (!items.item(stack.item)) {
            why = "unknown item " + stack.item;
            return false;
        }
        if (!used.insert(stack.item).second) {
            why = "duplicate item " + stack.item;
            return false;
        }
        std::string amount, extra;
        if (fields >> amount) {
            if (!amount.starts_with('x') || fields >> extra) return false;
            const auto* end = amount.data() + amount.size();
            const auto [next, ec] = std::from_chars(amount.data() + 1, end, stack.count);
            if (ec != std::errc{} || next != end || stack.count < 1) return false;
        }
        out.push_back(std::move(stack));
    }
    return !out.empty();
}

std::optional<std::int64_t> day(const WorldState& world, std::string_view key) {
    const auto value = world.get(key);
    if (!value) return 0;
    const auto* n = std::get_if<std::int64_t>(&*value);
    if (!n || *n < 0) return {};
    return *n;
}
} // namespace

std::optional<Crafting> Crafting::build(const data::Records& records,
                                        std::shared_ptr<const ItemLibrary> items,
                                        std::string& why) {
    auto fail = [&](const std::string& reason) -> std::optional<Crafting> {
        why = "systems.crafting: " + reason;
        return std::nullopt;
    };
    if (!items || records.ids<ItemDef>().empty()) return fail("requires data/items");
    Crafting result;
    result.items_ = std::move(items);
    std::string error;
    for (const auto& id : records.ids<RecipeDef>()) {
        const auto& def = *records.find<RecipeDef>(id);
        auto& recipe = result.recipes_[id];
        if (!stacks(*result.items_, def.ingredients, recipe.inputs, error))
            return fail(id + ".ingredients: " + error);
        if (!stacks(*result.items_, def.output, recipe.outputs, error))
            return fail(id + ".output: " + error);
    }
    for (const auto& id : records.ids<GatheringDef>()) {
        const auto& def = *records.find<GatheringDef>(id);
        auto& node = result.nodes_[id];
        if (!stacks(*result.items_, def.output, node.outputs, error))
            return fail(id + ".output: " + error);
        if (!(def.days >= 1 && def.days <= std::numeric_limits<int>::max()) ||
            std::floor(def.days) != def.days)
            return fail(id + ".days: expected positive whole days");
        node.days = static_cast<int>(def.days);
    }
    if (result.recipes_.empty() && result.nodes_.empty())
        return fail("requires data/recipes or data/gathering");
    return result;
}

Exchange Crafting::craft(Inventory& bag, std::string_view recipe) const {
    auto it = recipes_.find(recipe);
    if (it == recipes_.end()) return Exchange::Invalid;
    return exchangeItems(bag, *items_, it->second.inputs, it->second.outputs);
}

Gather Crafting::gather(Inventory& bag, WorldState& world, std::string_view node) const {
    auto it = nodes_.find(node);
    if (it == nodes_.end()) return Gather::Unknown;
    const auto key = std::string(prefix) + it->first;
    const auto now = day(world, "clock.day");
    const auto ready = day(world, key);
    if (!now || !ready || *now > std::numeric_limits<std::int64_t>::max() - it->second.days)
        return Gather::InvalidState;
    if (*now < *ready) return Gather::Depleted;
    if (exchangeItems(bag, *items_, {}, it->second.outputs) != Exchange::Applied)
        return Gather::NoRoom;
    world.set(key, *now + it->second.days);
    return Gather::Harvested;
}

bool Crafting::hasState(const WorldState& world) {
    const auto it = world.values().lower_bound(prefix);
    return it != world.values().end() && it->first.starts_with(prefix);
}

bool Crafting::compatible(const WorldState& world) const {
    if (!day(world, "clock.day")) return false;
    const auto& values = world.values();
    for (auto it = values.lower_bound(prefix); it != values.end() && it->first.starts_with(prefix);
         ++it) {
        auto ready = day(world, it->first);
        if (!nodes_.contains(std::string_view(it->first).substr(prefix.size())) || !ready ||
            *ready == 0)
            return false;
    }
    return true;
}
} // namespace obskur::rpg
