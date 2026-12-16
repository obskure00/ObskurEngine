#include "rpg/state/world_state.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <ostream> // doctest prints std::string through operator<< (MSVC needs it)
#include <string>
#include <vector>

using obskur::rpg::StateValue;
using obskur::rpg::WorldState;
using obskur::rpg::WorldStateChanged;
namespace scene = obskur::scene;

TEST_CASE("world state: typed values, counters and change events") {
    WorldState w;
    std::vector<std::string> events;
    const auto id = w.listen([&](const WorldStateChanged& c) {
        events.push_back(c.key + (c.before ? " changed" : " set"));
    });
    CHECK_FALSE(w.flag("town.bridge_repaired"));
    w.setFlag("town.bridge_repaired", true);
    CHECK(w.flag("town.bridge_repaired"));
    w.setFlag("town.bridge_repaired", true); // no change, no event
    w.set("player.name", std::string("Ash"));
    w.set("weather.wind", 0.5);
    CHECK(w.text("player.name") == "Ash");
    CHECK(w.number("weather.wind") == doctest::Approx(0.5));
    CHECK(w.integer("weather.wind") == 0);
    CHECK(w.add("gold_found") == 1);
    CHECK(w.add("gold_found", 4) == 5);
    CHECK(w.number("gold_found") == doctest::Approx(5.0));
    CHECK_FALSE(w.flag("gold_found")); // not a flag
    CHECK(events == std::vector<std::string>{"town.bridge_repaired set", "player.name set",
                                             "weather.wind set", "gold_found set",
                                             "gold_found changed"});
    w.unlisten(id);
    w.add("gold_found");
    CHECK(events.size() == 5);
    w.erase("gold_found");
    CHECK_FALSE(w.get("gold_found"));
}

TEST_CASE("world state: map deltas apply to a map's objects, and everything round-trips JSON") {
    WorldState w;
    scene::Scene s;
    auto& reg = s.registry();
    const auto object = [&](std::uint32_t id) {
        const entt::entity e = s.spawn({0.0f, 0.0f, 0.0f});
        reg.emplace<scene::PersistentId>(e, scene::PersistentId{7, id});
        reg.emplace<scene::Light>(e, scene::Light{});
        return e;
    };
    const entt::entity chest = object(3);
    const entt::entity lamp = object(4);
    const entt::entity loose = s.spawn({0.0f, 0.0f, 0.0f}); // no persistent id
    CHECK(w.removeForGood(s, chest));
    CHECK_FALSE(w.removeForGood(s, loose)); // destroyed, but nothing to remember
    CHECK(w.setPersistentField(reg, lamp, "Light", "radius", scene::FieldValue::ofNumber(99.0)));
    CHECK(reg.get<scene::Light>(lamp).radius == 99.0f);
    w.recordSpawn(7, "prefabs/Coin.json", {1.0f, 2.0f, 3.0f});
    w.setFlag("chest.opened", true);
    w.advance(12.5);
    s.step(1.0f / 60.0f);
    CHECK_FALSE(reg.valid(chest));

    // The map loads again: fresh entities with the same persistent ids.
    WorldState restored;
    REQUIRE(restored.fromJson(w.toJson()));
    CHECK(restored.toJson() == w.toJson());
    CHECK(restored.flag("chest.opened"));
    CHECK(restored.playSeconds() == doctest::Approx(12.5));
    CHECK_FALSE(restored.hour().has_value()); // the world has not run a day yet
    restored.setHour(18.25);
    WorldState evening;
    REQUIRE(evening.fromJson(restored.toJson()));
    REQUIRE(evening.hour().has_value());
    CHECK(*evening.hour() == doctest::Approx(18.25));
    scene::Scene again;
    auto& reg2 = again.registry();
    std::vector<entt::entity> fresh;
    for (const std::uint32_t id : {3u, 4u, 5u}) {
        const entt::entity e = again.spawn({0.0f, 0.0f, 0.0f});
        reg2.emplace<scene::PersistentId>(e, scene::PersistentId{7, id});
        reg2.emplace<scene::Light>(e, scene::Light{});
        fresh.push_back(e);
    }
    CHECK(restored.applyDelta(again, 7) == 2);
    CHECK_FALSE(reg2.valid(fresh[0]));                        // the chest stays gone
    CHECK(reg2.get<scene::Light>(fresh[1]).radius == 99.0f);  // the lamp keeps its radius
    CHECK(reg2.get<scene::Light>(fresh[2]).radius == 64.0f);  // untouched
    REQUIRE(restored.delta(7) != nullptr);
    REQUIRE(restored.delta(7)->spawned.size() == 1);
    CHECK(restored.delta(7)->spawned[0].prefab == "prefabs/Coin.json");
    CHECK(restored.applyDelta(again, 8) == 0); // another map
    CHECK_FALSE(restored.fromJson("[1]"));
}
