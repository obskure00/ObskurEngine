#pragma once

// Every RPG record type (ARCHITECTURE.md §15.2): stats, levels and classes, statuses, items and
// loot, factions, the damage rules, abilities and projectiles. The engine registers them on its
// records, so a game project's data/ folders load as typed records (and the Database panel edits
// them); obskur_cook validate checks them field by field.

namespace obskur::data {
class Records;
}

namespace obskur::rpg {

void registerRecords(data::Records& records);

} // namespace obskur::rpg
