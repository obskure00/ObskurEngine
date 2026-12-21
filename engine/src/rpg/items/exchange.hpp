#pragma once

#include "rpg/items/items.hpp"

namespace obskur::rpg {
enum class Exchange { Applied, Invalid, Missing, NoRoom };

// Remove inputs before testing capacity for outputs. A failed exchange leaves
// the entire inventory intact, including slot order, quick slots and purse.
Exchange exchangeItems(Inventory& bag, const ItemLibrary& items, std::span<const ItemStack> inputs,
                       std::span<const ItemStack> outputs);
} // namespace obskur::rpg
