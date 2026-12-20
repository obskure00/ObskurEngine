#pragma once

// The stock character screen (ARCHITECTURE.md §15.12, roadmap M12.9), built with the widget
// toolkit: four tabs, Inventory (a button per slot, three to a row, scrolling past three rows:
// confirm equips or uses, Interact picks up for swapping or quick assignment), Equipment (a button
// per slot: confirm takes the item off), Stats (each listed stat, resources as current / max) and
// Abilities (known and granted abilities with cost and cooldown). The shoulder buttons switch tabs,
// the d-pad moves, South confirms, East closes. The pages refresh after every change.

#include "ui/screen.hpp"

#include <entt/entity/entity.hpp>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace obskur::rpg {
class AbilityLibrary;
class ItemLibrary;
} // namespace obskur::rpg

namespace obskur {

class Engine;

struct CharacterScreenDesc {
    entt::entity actor = entt::null;
    std::shared_ptr<const rpg::ItemLibrary> items;
    std::shared_ptr<const rpg::AbilityLibrary> abilities; // may be null
    std::vector<std::string> stats{"hp", "mp", "attack", "defence", "crit"};
    std::function<void()> onClose;
};

// Pushes the screen onto the engine's UI stack and returns it.
ui::Screen& pushCharacterScreen(Engine& engine, CharacterScreenDesc desc);

} // namespace obskur
