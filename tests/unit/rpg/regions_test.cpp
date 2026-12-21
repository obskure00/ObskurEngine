#include "rpg/state/regions.hpp"
#include "sim/scene/prefab.hpp"
#include "sim/world/tiled_map.hpp"

#include <doctest/doctest.h>
#include <ostream>

using namespace obskur;

TEST_CASE("regional routes store only directed exits and resolve forward references") {
    auto region = [](const char* path, const char* to) {
        world::TiledMap map;
        map.path = path;
        world::MapObject spawn;
        spawn.name = "gate";
        spawn.cls = "Spawn";
        spawn.layerClass = "Entities";
        map.objects.push_back(spawn);
        world::MapObject door;
        door.id = 42;
        door.cls = "Warp";
        door.layerClass = "Entities";
        for (const auto* name : {"targetMap", "targetSpawn"}) {
            world::Property p;
            p.name = name;
            p.type = "string";
            p.text = p.name == "targetMap" ? to : "gate";
            door.properties.push_back(p);
        }
        map.objects.push_back(door);
        return map;
    };
    rpg::RouteGraph graph;
    graph.index(region("maps/a.tmj", "b.tmj"));
    CHECK(graph.reachable("maps/a.tmj").size() == 1);
    CHECK(graph.reachable("unknown").empty());
    graph.index(region("maps/b.tmj", "inn/c.tmj"));
    graph.index(region("maps/inn/c.tmj", "../a.tmj"));
    const auto& exits = graph.regions().at("maps/a.tmj").exits;
    REQUIRE(exits.size() == 1);
    CHECK(exits[0].object == 42);
    CHECK(exits[0].target == "maps/b.tmj");
    CHECK(exits[0].spawn == "gate");
    CHECK(graph.reachable("maps/inn/c.tmj").size() == 3);
    auto broken = region("maps/b.tmj", "inn/c.tmj");
    broken.objects.front().layerClass = "Notes";
    graph.index(broken);
    CHECK_FALSE(graph.hasSpawn("maps/b.tmj", "gate"));
    CHECK(graph.reachable("maps/a.tmj").size() == 1);
    CHECK(graph.reachable("maps/b.tmj").size() == 3);
}

TEST_CASE("regional schedules require an unambiguous virtual stop at every hour") {
    const auto plan = rpg::itinerary("6-18 maps/a.tmj#pier work, 18-6 maps/b.tmj#bed sleep");
    REQUIRE(plan);
    CHECK((*plan)[0].spawn == "bed");
    CHECK((*plan)[6].map == "maps/a.tmj");
    CHECK((*plan)[17].activity == "work");
    CHECK((*plan)[18].map == "maps/b.tmj");
    CHECK((*plan)[23].activity == "sleep");
    CHECK(rpg::itinerary("0-24 a.tmj#gate rest"));
    for (const auto* text :
         {"", "0-23 a.tmj#gate rest", "0-24 a.tmj#gate rest,",
          "0-24 a.tmj#gate rest, 22-2 b.tmj#bed sleep", "0-24 a.tmj# rest", "0-24 a.tmj#a#b rest",
          "0-24 bad rest", "0-24 /a.tmj#gate rest", "0-24 ../a.tmj#gate rest",
          "0-25 a.tmj#gate rest", "0-0 a.tmj#gate rest", "0-24 a.tmj#gate rest extra"}) {
        CAPTURE(text);
        CHECK_FALSE(rpg::itinerary(text));
    }
    scene::Prefab prefab;
    CHECK_FALSE(rpg::validTravelPrefab(prefab));
    prefab.components.emplace_back().type = "Npc";
    CHECK(rpg::validTravelPrefab(prefab));
    for (const auto* type : {"PartyMember", "PlayerControl", "PlayerController"}) {
        prefab.components.emplace_back().type = type;
        CHECK_FALSE(rpg::validTravelPrefab(prefab));
        prefab.components.pop_back();
    }
}
