// NPC records, bark lines and portrait moods (roadmap M14.2).

#include "rpg/dialogue/npc.hpp"

#include <doctest/doctest.h>

#include <string>
#include <vector>

namespace rpg = obskur::rpg;

TEST_CASE("bark lines are split at bars, trimmed, and empty ones dropped") {
    rpg::NpcDef def;
    CHECK(rpg::barkLines(def).empty());
    def.barks = " Halt! | | Move along.|";
    CHECK(rpg::barkLines(def) == std::vector<std::string>{"Halt!", "Move along."});
}

TEST_CASE("a portrait mood picks the image next to the base one") {
    CHECK(rpg::portraitFor("portraits/mira.png", "") == "portraits/mira.png");
    CHECK(rpg::portraitFor("portraits/mira.png", "smile") == "portraits/mira_smile.png");
    CHECK(rpg::portraitFor("mira", "sad") == "mira_sad");
    CHECK(rpg::portraitFor("portraits/mira.png", "other/x.png") == "other/x.png");
}
