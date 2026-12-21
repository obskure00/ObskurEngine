#include "rpg/save/save.hpp"
#include "rpg/state/world_state.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <limits>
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
    CHECK(w.listenerCount() == 0);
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
    CHECK(w.listenerCount() == 1);
    w.unlisten(id);
    CHECK(w.listenerCount() == 0);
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

TEST_CASE("world state: invalid saves return an error without changing the running world") {
    for (const char* json :
         {R"({"values":{"xp":9223372036854775808}})",
          R"({"playSeconds":"12"})",
          R"({"playSeconds":-1})",
          R"({"hour":false})",
          R"({"hour":25})",
          R"({"hour":-1})",
          R"({"maps":{"garden":{}}})",
          R"({"maps":{"4a":{}}})",
          R"({"maps":{"-1":{}}})",
          R"({"maps":{"4294967296":{}}})",
          R"({"maps":{"1":{},"01":{}}})",
          R"({"maps":{"1":true}})",
          R"({"maps":{"1":{"removed":{}}}})",
          R"({"maps":{"1":{"removed":["3"]}}})",
          R"({"maps":{"1":{"removed":[4294967296]}}})",
          R"({"maps":{"1":{"changed":[]}}})",
          R"({"maps":{"1":{"changed":{"2":{}}}}})",
          R"({"maps":{"1":{"changed":{"2x":[]}}}})",
          R"({"maps":{"1":{"changed":{"1":[],"01":[]}}}})",
          R"({"maps":{"1":{"changed":{"1":[false]}}}})",
          R"({"maps":{"1":{"changed":{"1":[{"component":"Body","field":3,"value":1}]}}}})",
          R"({"maps":{"1":{"changed":{"1":[{"component":"Body","field":"vz","value":{}}]}}}})",
          R"({"maps":{"1":{"spawned":{}}}})",
          R"({"maps":{"1":{"spawned":[false]}}})",
          R"({"maps":{"1":{"spawned":[{"prefab":4,"pos":[0,1,2]}]}}})",
          R"({"maps":{"1":{"spawned":[{"prefab":"a","pos":[0,1]}]}}})",
          R"({"maps":{"1":{"spawned":[{"prefab":"a","pos":[0,1,"1"]}]}}})",
          R"({"maps":{"1":{"spawned":[{"prefab":"a","pos":[0,1,1e50]}]}}})"}) {
        CAPTURE(json);
        WorldState w;
        w.setFlag("quest", true);
        w.recordSpawn(42, "Coin", {1, 2, 3});
        w.setHour(8.5);
        w.advance(21);
        const auto before = w.toJson();
        std::string error;
        CHECK_FALSE(w.fromJson(json, &error));
        CHECK_FALSE(error.empty());
        CHECK(w.toJson() == before);
    }
}

TEST_CASE("world state: valid boundary IDs and legacy defaults retain change listeners") {
    WorldState w;
    int calls = 0;
    w.listen([&](const WorldStateChanged&) { ++calls; });
    REQUIRE(w.fromJson(
        R"({"maps":{"4294967295":{"removed":[4294967295],"changed":{"0":[]}}},"values":{"n":9223372036854775807},"hour":24})"));
    const auto* delta = w.delta(UINT32_MAX);
    REQUIRE(delta);
    CHECK(delta->removed.contains(UINT32_MAX));
    CHECK(delta->changed.contains(0));
    CHECK(w.integer("n") == INT64_MAX);
    CHECK(w.hour() == 24);
    REQUIRE(w.fromJson("{}"));
    CHECK_FALSE(w.hour());
    CHECK(w.playSeconds() == 0);
    CHECK(w.values().empty());
    CHECK(w.delta(UINT32_MAX) == nullptr);
    CHECK(calls == 0);
    w.setFlag("restored", true);
    CHECK(calls == 1);
}

TEST_CASE("save version: reject unsupported versions before narrowing or migrating") {
    using Json = nlohmann::json;
    obskur::rpg::SaveFormat format;
    for (const auto& version : Json::array(
             {-4294967295LL, 0, 4, 4294967297ULL, 4294967298ULL, UINT64_MAX, "1", 1.0, nullptr})) {
        Json doc = {{"version", version}, {"actors", Json::array()}};
        const auto before = doc;
        CHECK_FALSE(format.migrate(doc));
        CHECK(doc == before);
    }
    Json original = {{"version", 1}, {"actors", Json::array({"hero"})}};
    auto next = original;
    CHECK_FALSE(obskur::rpg::SaveFormat(4).migrate(next));
    CHECK(next == original);
    REQUIRE(format.migrate(next));
    CHECK(next["party"] == original["actors"]);
    CHECK(next["version"] == 3);
    CHECK(next["encounters"] == Json::array());
    CHECK_FALSE(next.contains("actors"));
    CHECK(format.migrate(next));
}

TEST_CASE("world state: restored counters saturate at signed limits without wrapping") {
    WorldState w;
    REQUIRE(w.fromJson(
        R"({"values":{"hi":9223372036854775807,"lo":-9223372036854775808,"large":1e30,"small":-1e30,"fraction":-2.75}})"));
    CHECK(w.integer("large") == INT64_MAX);
    CHECK(w.integer("small") == INT64_MIN);
    CHECK(w.integer("fraction") == -2);
    int changes = 0;
    w.listen([&](const WorldStateChanged&) { ++changes; });
    CHECK(w.add("hi") == INT64_MAX);
    CHECK(w.add("lo", -1) == INT64_MIN);
    CHECK(changes == 0);
    CHECK(w.add("hi", INT64_MIN) == -1);
    CHECK(w.add("lo", INT64_MAX) == -1);
    CHECK(changes == 2);
    w.set("nan", std::numeric_limits<double>::quiet_NaN());
    CHECK(w.integer("nan") == 0);
}

TEST_CASE("save files: atomic writes reject redirected staging or destination files") {
    const auto root = std::filesystem::temp_directory_path() / "obskur_tests" / "save_redirect";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    const auto original = root / "original";
    const auto file = root / "save";
    const auto staging = root / "save.tmp";
    REQUIRE(obskur::rpg::writeAtomic(original, "original"));
    std::error_code ec;
    std::filesystem::create_symlink(original, staging, ec);
    if (ec) {
        MESSAGE("Symlink creation unavailable on this host: " << ec.message());
        return;
    }
    CHECK_FALSE(obskur::rpg::writeAtomic(file, "replacement"));
    CHECK_FALSE(std::filesystem::exists(file));
    REQUIRE(std::filesystem::is_symlink(staging));
    std::filesystem::rename(staging, file);
    CHECK_FALSE(obskur::rpg::writeAtomic(file, "replacement"));
    CHECK(std::filesystem::is_symlink(file));
    CHECK_FALSE(std::filesystem::exists(staging));
    std::string contents;
    std::ifstream(original) >> contents;
    CHECK(contents == "original");
}

TEST_CASE("saved positions require exactly three finite coordinates in float range") {
    using obskur::rpg::savedPosition;
    const auto limit = std::numeric_limits<float>::max();
    const auto position = savedPosition({-limit, 0.125, limit});
    REQUIRE(position);
    CHECK(*position == glm::vec3{-limit, 0.125f, limit});
    CHECK_FALSE(savedPosition(nlohmann::json::object()));
    CHECK_FALSE(savedPosition({1, 2}));
    CHECK_FALSE(savedPosition({1, 2, 3, 4}));
    CHECK_FALSE(savedPosition({0, "0", 0}));
    CHECK_FALSE(savedPosition({0, 0, true}));
    CHECK_FALSE(savedPosition({std::numeric_limits<double>::quiet_NaN(), 0, 1}));
    CHECK_FALSE(savedPosition({0, std::numeric_limits<double>::infinity(), 1}));
    CHECK_FALSE(savedPosition({0, 0, -1.0e100}));
}
