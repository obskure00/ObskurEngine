#pragma once

// Equipment (ARCHITECTURE.md §15.4, roadmap M12.5). An Equipment component has slots, each with
// the sprite layer order its items draw at, and the item in each. Equipping an item
//
//   - takes it from the inventory (when one is given) and puts the slot's previous item back,
//   - applies its modifiers to the stats under the source "equip:<slot>",
//   - shows its `layer` sheet as the SpriteLayer named after the slot, with its palette `swap`,
//   - grants its `abilities` while worn (Equipment::abilities).
//
// Layer sheets share the body sheet's layout, so the body's Animator drives every layer.

#include "rpg/items/items.hpp"
#include "sim/scene/components.hpp"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::rpg {

struct EquipSlot {
    std::string name;
    int layerOrder = 1; // below 0: drawn under the body (a cape, a shield on the back)
};

// back (−1), body (1), legs (2), head (3), weapon (4), offhand (5).
std::vector<EquipSlot> defaultEquipSlots();

struct Equipment {
    std::vector<EquipSlot> slots = defaultEquipSlots();
    std::map<std::string, std::string, std::less<>> items; // slot → item id

    const EquipSlot* slot(std::string_view name) const;
    // The item in a slot, or empty.
    std::string_view item(std::string_view slot) const;
    // The abilities every worn item grants, in slot order, without repeats.
    std::vector<std::string> abilities(const ItemLibrary& library) const;
};

enum class EquipResult : std::uint8_t {
    Equipped,
    NotEquipment,   // unknown item, or one without a slot
    NoSlot,         // its slot is not one of the equipment's
    NotInInventory, // an inventory was given and has none
    InventoryFull,  // the previous item would not fit back
};

// Equips item; stats and layers may be null.
EquipResult equip(const ItemLibrary& library, Equipment& equipment, std::string_view item,
                  Inventory* inventory = nullptr, StatBlock* stats = nullptr,
                  scene::SpriteLayers* layers = nullptr);
// Takes off a slot's item (back into the inventory when one is given). False when the slot is
// empty or the inventory is full.
bool unequip(const ItemLibrary& library, Equipment& equipment, std::string_view slot,
             Inventory* inventory = nullptr, StatBlock* stats = nullptr,
             scene::SpriteLayers* layers = nullptr);
// Applies every worn item's modifiers and layers again (after loading, or a new stat block).
void refreshEquipment(const ItemLibrary& library, const Equipment& equipment,
                      StatBlock* stats = nullptr, scene::SpriteLayers* layers = nullptr);

} // namespace obskur::rpg
