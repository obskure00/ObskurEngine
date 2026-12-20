#include "rpg/items/equipment.hpp"

#include <algorithm>

namespace obskur::rpg {

namespace {

std::string sourceOf(std::string_view slot) {
    return "equip:" + std::string(slot);
}

// Puts a slot's worn item on the stats and layers (or clears them when the slot is empty).
void apply(const ItemLibrary& library, const Equipment& equipment, const EquipSlot& slot,
           StatBlock* stats, scene::SpriteLayers* layers) {
    const std::string_view id = equipment.item(slot.name);
    const ItemLibrary::Item* item = id.empty() ? nullptr : library.item(id);
    if (stats != nullptr) {
        stats->removeSource(sourceOf(slot.name));
        if (item != nullptr) {
            for (Modifier m : item->modifiers) {
                m.source = sourceOf(slot.name);
                stats->addModifier(std::move(m));
            }
        }
    }
    if (layers != nullptr) {
        if (item != nullptr && !item->def.layer.empty()) {
            scene::SpriteLayer l;
            l.name = slot.name;
            l.path = item->def.layer;
            l.order = slot.layerOrder;
            l.swap = static_cast<std::uint8_t>(std::clamp(item->def.swap, 0, 255));
            layers->set(std::move(l));
        } else {
            layers->remove(slot.name);
        }
    }
}

} // namespace

std::vector<EquipSlot> defaultEquipSlots() {
    return {{"back", -1}, {"body", 1}, {"legs", 2}, {"head", 3}, {"weapon", 4}, {"offhand", 5}};
}

const EquipSlot* Equipment::slot(std::string_view name) const {
    for (const EquipSlot& s : slots) {
        if (s.name == name) return &s;
    }
    return nullptr;
}

std::string_view Equipment::item(std::string_view slotName) const {
    const auto it = items.find(slotName);
    return it == items.end() ? std::string_view{} : std::string_view(it->second);
}

std::vector<std::string> Equipment::abilities(const ItemLibrary& library) const {
    std::vector<std::string> out;
    for (const EquipSlot& s : slots) {
        const ItemLibrary::Item* item = library.item(this->item(s.name));
        if (item == nullptr) continue;
        for (std::string& a : splitList(item->def.abilities)) {
            if (std::find(out.begin(), out.end(), a) == out.end()) out.push_back(std::move(a));
        }
    }
    return out;
}

EquipResult equip(const ItemLibrary& library, Equipment& equipment, std::string_view id,
                  Inventory* inventory, StatBlock* stats, scene::SpriteLayers* layers) {
    const ItemLibrary::Item* item = library.item(id);
    if (item == nullptr || item->def.slot.empty()) return EquipResult::NotEquipment;
    const EquipSlot* slot = equipment.slot(item->def.slot);
    if (slot == nullptr) return EquipResult::NoSlot;
    const std::string selected(id);
    if (inventory != nullptr) {
        if (!inventory->has(selected)) return EquipResult::NotInInventory;
        auto staged = *inventory;
        staged.remove(selected, 1);
        const std::string previous(equipment.item(slot->name));
        if (!previous.empty() && staged.add(library, previous, 1) != 0)
            return EquipResult::InventoryFull;
        *inventory = std::move(staged);
    }
    equipment.items[slot->name] = selected;
    apply(library, equipment, *slot, stats, layers);
    return EquipResult::Equipped;
}

bool unequip(const ItemLibrary& library, Equipment& equipment, std::string_view slotName,
             Inventory* inventory, StatBlock* stats, scene::SpriteLayers* layers) {
    const EquipSlot* slot = equipment.slot(slotName);
    const auto it = equipment.items.find(slotName);
    if (slot == nullptr || it == equipment.items.end()) return false;
    if (inventory != nullptr && inventory->add(library, it->second, 1) != 0) return false;
    equipment.items.erase(it);
    apply(library, equipment, *slot, stats, layers);
    return true;
}

void refreshEquipment(const ItemLibrary& library, const Equipment& equipment, StatBlock* stats,
                      scene::SpriteLayers* layers) {
    for (const EquipSlot& s : equipment.slots) apply(library, equipment, s, stats, layers);
}

} // namespace obskur::rpg
