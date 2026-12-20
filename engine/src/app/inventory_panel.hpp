#pragma once

#include "app/character_screen.hpp"

namespace obskur {

// The stock inventory and gameplay shortcuts share the actor's current bag.
bool useQuickItem(Engine& engine, entt::entity actor, const rpg::ItemLibrary& items,
                  std::size_t index);

void addInventoryPanel(Engine& engine, ui::Screen& screen, ui::Tabs& tabs,
                       const CharacterScreenDesc& desc);
} // namespace obskur
