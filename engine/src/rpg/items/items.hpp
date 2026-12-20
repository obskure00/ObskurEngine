#pragma once

// Items, inventories, loot, chests and pickups (ARCHITECTURE.md §15.4, roadmap M12.4).
//
// Records (folder `items/`):
//
//     "potion": { "name": "item.potion", "icon": "ui/items/potion.png", "category": "consumable",
//                 "stackSize": 10, "value": 25, "use": "heal hp 30; status regen" }
//     "gold":   { "category": "currency" }
//     "sword":  { "category": "equipment", "stackSize": 1, "slot": "weapon",
//                 "modifiers": "attack +4" }
//
// - `use`: steps separated by ';': `heal <stat> <n>`, `damage <stat> <n>`, `status <id>`,
//   `cure <tag>`, `event <name>` (an event for scripts, run when the item is used).
// - category `currency` uses a signed 64-bit balance and takes no inventory slots.
//
// Loot tables (folder `loot/`):
//
//     "chest_small": { "rolls": 2, "guaranteed": "gold x10",
//                      "entries": "potion w3 x1-2, gold w5 x5-20, table:gems w1 L5-99, nothing w4"
//                      }
//
// - entries: `<item> w<weight> [x<min>[-<max>]] [L<min>-<max>]`, `table:<id> w<weight>` rolls
//   another table, `nothing w<weight>` drops nothing. `L` limits an entry to a level range.
// - guaranteed: `<item> [x<min>[-<max>]]`, always dropped.
// Rolls use the scene's seeded generator, so a seed gives the same loot everywhere.

#include "core/rng.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/stats/stats.hpp"
#include "rpg/stats/status.hpp"
#include "sim/data/records.hpp"
#include "sim/scene/reflect.hpp"

#include <entt/entity/entity.hpp>
#include <entt/entity/fwd.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::scene {
class Scene;
struct SystemContext;
} // namespace obskur::scene

namespace obskur::rpg {

class WorldState;

struct ItemDef {
    std::string id;
    std::string name;        // string keys
    std::string description;
    std::string icon;        // an image path for menus and pickups
    std::string category = "misc"; // consumable, equipment, key, material, currency, ...
    int stackSize = 99;
    int value = 0; // base price
    std::string use;
    std::string slot;      // equipment: the slot it goes in
    std::string modifiers; // equipment: "attack +4, speed -5%"
    std::string layer;     // equipment: the sprite layer sheet worn (M12.5)
    int swap = 0;          // equipment: the layer's palette swap, for colour variants
    std::string abilities; // equipment: abilities it grants while worn ("slash, parry")
};
OBSKUR_RECORD(ItemDef, id, name, description, icon, category, stackSize, value, use, slot,
              modifiers, layer, swap, abilities)

struct LootTableDef {
    std::string id;
    int rolls = 1;
    std::string entries;
    std::string guaranteed;
};
OBSKUR_RECORD(LootTableDef, id, rolls, entries, guaranteed)

// Registers the "items" and "loot" folders.
void registerItemRecords(data::Records& records);

struct ItemStack {
    std::string item;
    int count = 0;
    bool operator==(const ItemStack&) const = default;
};

class ItemLibrary {
public:
    struct UseStep {
        enum class Kind : std::uint8_t { Heal, Damage, Status, Cure, Event };
        Kind kind = Kind::Event;
        std::string target; // stat, status id, tag or event name
        double amount = 0.0;
    };
    struct Item {
        ItemDef def;
        std::vector<UseStep> use;
        std::vector<Modifier> modifiers; // source "item:<id>"
        bool currency = false;
    };
    struct LootEntry {
        enum class Kind : std::uint8_t { Item, Table, Nothing };
        Kind kind = Kind::Item;
        std::string id;
        int weight = 1;
        int minCount = 1, maxCount = 1;
        int minLevel = 0, maxLevel = 1 << 30;
    };
    struct Loot {
        LootTableDef def;
        std::vector<LootEntry> entries;
        std::vector<LootEntry> guaranteed;
    };

    // Parses every def; with a sheet and a status library, also checks the stats, statuses and
    // modifiers items name. Errors are "id: why". Unknown items in tables and loops between
    // tables are errors.
    static std::optional<ItemLibrary> build(std::span<const ItemDef> items,
                                            std::span<const LootTableDef> tables,
                                            const StatSheet* sheet = nullptr,
                                            const StatusLibrary* statuses = nullptr,
                                            std::vector<std::string>* errors = nullptr);
    static std::optional<ItemLibrary> fromRecords(const data::Records& records,
                                                  const StatSheet* sheet = nullptr,
                                                  const StatusLibrary* statuses = nullptr,
                                                  std::vector<std::string>* errors = nullptr);

    const Item* item(std::string_view id) const;
    const Loot* loot(std::string_view id) const;

    // Rolls a table at a level: its guaranteed drops, then `rolls` weighted picks among the
    // entries whose level range covers the level. Equal items are merged, in first-drop order.
    std::vector<ItemStack> roll(std::string_view table, Rng& rng, int level = 1) const;

private:
    void rollInto(const Loot& loot, Rng& rng, int level, std::vector<ItemStack>& out) const;

    std::map<std::string, Item, std::less<>> items_;
    std::map<std::string, Loot, std::less<>> loot_;
};

// "potion x2, gold x50" → stacks (counts default to 1). False and *error on a bad list.
bool parseStacks(std::string_view text, std::vector<ItemStack>& out, std::string* error = nullptr);

// A slot list with stacking rules plus an unlimited purse for currencies. Also a component.
class Inventory {
public:
    explicit Inventory(int capacity = 20) : capacity_(std::max(0, capacity)) {}

    // Adds up to count: first into stacks of the same item, then into free slots. Returns how
    // many did not fit (0: all of them). An unknown item adds nothing.
    int add(const ItemLibrary& library, std::string_view item, int count = 1);
    // Whether add would take all of them.
    bool fits(const ItemLibrary& library, std::string_view item, int count = 1) const;
    // Removes up to count, from the last stacks first; returns how many were removed.
    int remove(std::string_view item, int count = 1);
    // Saturates at INT_MAX. The purse retains the full balance.
    int count(std::string_view item) const;
    bool has(std::string_view item, int count = 1) const { return this->count(item) >= count; }

    // Packed slots can exchange positions. Quick slots refer to usable items
    // by ID, never by position, and clear when the last copy leaves the bag.
    bool swapStacks(std::size_t from, std::size_t to);
    bool assignQuick(const ItemLibrary& library, std::size_t slot, std::string_view item);
    const auto& quickSlots() const { return quick_; }

    // Check a staged change against the existing slot and purse layout.
    std::optional<std::string> checkRecords(const data::Records& records) const;
    // Legacy saves without project stats discard missing records before validation.
    void discardMissing(const data::Records& records);

    const std::vector<ItemStack>& slots() const { return slots_; }
    int capacity() const { return capacity_; }
    // Shrinking a bag never discards occupied slots or produces an unloadable save.
    void setCapacity(int capacity) {
        capacity_ = std::max(static_cast<int>(slots_.size()), capacity);
    }
    const std::map<std::string, std::int64_t, std::less<>>& purse() const { return purse_; }

    std::string toJson() const;
    bool fromJson(std::string_view json, std::string* error = nullptr);

private:
    std::array<std::string, 2> quick_{};
    int capacity_;
    std::vector<ItemStack> slots_;
    std::map<std::string, std::int64_t, std::less<>> purse_;
};

// Uses one of an item: runs its steps on the user's stats and statuses (either may be null) and
// removes it. Returns false (and changes nothing) when the inventory has none or the item has
// no use. Event steps are appended to events.
bool useItem(const ItemLibrary& library, Inventory& inventory, std::string_view item,
             StatBlock* stats, StatusEffects* statuses, std::vector<std::string>* events = nullptr);

// Component: a container that gives its contents once, to whoever opens it. Fields are Tiled
// properties ("Chest.loot"); `opened` persists through the world state when the chest has a
// PersistentId, so an emptied chest stays empty when its map loads again.
struct Chest {
    std::string loot;  // a loot table
    std::string items; // fixed contents, "potion x2, gold x50"
    int level = 0;     // the loot level; 0: the opener's level (1 without stats)
    bool opened = false;
};
OBSKUR_COMPONENT(Chest, loot, items, level, opened)

// Component: an item lying in the world. It pops out in a small 3D arc, lands, then flies to
// the nearest collector (an entity with an Inventory and a PlayerController) within
// magnetRadius and is collected on contact.
struct Pickup {
    std::string item;
    int count = 1;
    float magnetRadius = 24.0f;
    // Runtime state.
    glm::vec3 velocity{0.0f};
    float groundZ = 0.0f;
    bool landed = true;
};
OBSKUR_COMPONENT(Pickup, item, count, magnetRadius)

// Events.
struct ChestOpened {
    entt::entity actor = entt::null;
    entt::entity chest = entt::null;
    std::vector<ItemStack> items;
};
struct PickedUp {
    entt::entity collector = entt::null;
    std::string item;
    int count = 0;
};

void registerItemTypes(); // Chest and Pickup for prefabs and scripts

// Spawns a pickup at pos that pops out in a random direction (from rng).
entt::entity spawnPickup(scene::Scene& scene, glm::vec3 pos, ItemStack stack, Rng& rng);

// The "containers" and "pickups" systems (Gameplay phase). Chests open on Interacted with a
// Chest target: contents go to the actor's Inventory and what does not fit pops out as pickups.
// world (may be null) remembers opened chests and collected map pickups.
class ItemSystems {
public:
    ItemSystems(scene::Scene& scene, std::shared_ptr<const ItemLibrary> library,
                WorldState* world = nullptr);
    ~ItemSystems();
    ItemSystems(const ItemSystems&) = delete;
    ItemSystems& operator=(const ItemSystems&) = delete;

    const ItemLibrary& library() const { return *library_; }

private:
    void onInteracted(const Interacted& hit);
    void update(scene::SystemContext& ctx);

    scene::Scene* scene_;
    std::shared_ptr<const ItemLibrary> library_;
    WorldState* world_;
    std::vector<std::pair<entt::entity, entt::entity>> opens_; // actor, chest
};

} // namespace obskur::rpg
