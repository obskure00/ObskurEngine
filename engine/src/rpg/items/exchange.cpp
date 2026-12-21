#include "rpg/items/exchange.hpp"

namespace obskur::rpg {
Exchange exchangeItems(Inventory& bag, const ItemLibrary& items, std::span<const ItemStack> inputs,
                       std::span<const ItemStack> outputs) {
    if (inputs.empty() && outputs.empty()) return Exchange::Invalid;
    Inventory staged = bag;
    for (const auto& stack : inputs) {
        if (stack.count <= 0 || !items.item(stack.item)) return Exchange::Invalid;
        if (staged.remove(stack.item, stack.count) != stack.count) return Exchange::Missing;
    }
    for (const auto& stack : outputs) {
        if (stack.count <= 0 || !items.item(stack.item)) return Exchange::Invalid;
        if (staged.add(items, stack.item, stack.count) != 0) return Exchange::NoRoom;
    }
    bag = std::move(staged);
    return Exchange::Applied;
}
} // namespace obskur::rpg
