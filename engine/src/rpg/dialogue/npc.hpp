#pragma once

// NPCs and barks (ARCHITECTURE.md §15.5, §15.8, roadmap M14.2).
//
// - NpcDef records (folder "npcs"): who an NPC is in dialogue: the name plate, the portrait, the
//   speaker blip, the story and knot a talk starts at, and short barks.
// - Npc component: an entity that talks. `def` names its record; `story` and `knot` override the
//   record's (a guard who says something else on one map). Interacting with it starts the knot.
// - Bark component: a line shown over an entity's head for a while (Engine::bark), drawn by the
//   engine; NPCs with barks say one when the player comes near, now and then.

#include "sim/data/records.hpp"
#include "sim/scene/reflect.hpp"

#include <entt/entity/entity.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::rpg {

struct NpcDef {
    std::string id;
    std::string name;     // the name plate; text or a string key
    std::string portrait; // an image; "#portrait:smile" shows <stem>_smile<ext> next to it
    std::string blip;     // a sound played as the text types; empty: none
    double blipEvery = 2.0; // characters per blip
    std::string story;      // a .ink.json
    std::string knot;       // where talking starts; empty: the story's start
    std::string barks;      // lines said when the player comes near, separated by '|'
    double barkRange = 48.0;
    std::string shop{}, schedule{};
    double barkCooldown = 8.0; // seconds between barks
    std::string travelPrefab{}; // regional schedule, spawned at the active map's stop
};
OBSKUR_RECORD(NpcDef, id, name, portrait, blip, blipEvery, story, knot, barks, barkRange,
              barkCooldown, shop, schedule, travelPrefab)

void registerNpcRecords(data::Records& records); // folder "npcs"

struct Npc {
    std::string def;
    std::string story; // overrides the record's
    std::string knot;  // overrides the record's
    // Runtime.
    float barkWait = 0.0f; // seconds before it may bark again
    std::size_t nextBark = 0;
};
OBSKUR_COMPONENT(Npc, def, story, knot)

struct Bark {
    std::string text;
    float seconds = 3.0f;
    float age = 0.0f;
};

// Events (Scene::events()): a talk started by interacting with an NPC, and any dialogue session
// ending.
struct Talked {
    entt::entity actor = entt::null; // who talks to the NPC
    entt::entity npc = entt::null;
    std::string def;
};
struct DialogueEnded {
    entt::entity actor = entt::null;
    entt::entity npc = entt::null; // the speaker; null when none
};

void registerNpcTypes(); // Npc

// The barks of a record: its `barks` split at '|', trimmed, empty ones dropped.
std::vector<std::string> barkLines(const NpcDef& def);
// "portraits/mira.png" with mood "smile" → "portraits/mira_smile.png"; a mood that looks like a
// path (it has a '/' or a '.') is returned as is; an empty mood gives the base.
std::string portraitFor(std::string_view base, std::string_view mood);

} // namespace obskur::rpg
