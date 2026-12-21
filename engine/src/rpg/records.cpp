#include "rpg/records.hpp"
#include "rpg/shops/shops.hpp"

#include "rpg/abilities/abilities.hpp"
#include "rpg/ai/brain.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/combat/hitboxes.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/items/crafting.hpp"
#include "rpg/items/items.hpp"
#include "rpg/quests/quests.hpp"
#include "rpg/state/reputation.hpp"
#include "rpg/stats/skills.hpp"
#include "rpg/stats/stats.hpp"
#include "rpg/stats/status.hpp"

namespace obskur::rpg {

void registerRecords(data::Records& records) {
    registerStatRecords(records);
    records.registerType<SkillDef>("skills");
    registerStatusRecords(records);
    registerItemRecords(records);
    records.registerType<RecipeDef>("recipes");
    records.registerType<GatheringDef>("gathering");
    registerFactionRecords(records);
    records.registerType<StandingRule>("standing_rules");
    registerDamageRecords(records);
    registerAbilityRecords(records);
    registerBrainRecords(records);
    registerEnemyRecords(records);
    records.registerType<ShopDef>("shops");
    registerNpcRecords(records);
    registerQuestRecords(records);
}

} // namespace obskur::rpg
