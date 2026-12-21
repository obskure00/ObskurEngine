#include "app/engine.hpp"
#include "render_fixture.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/party/party.hpp"
#include "rpg/quests/quests.hpp"
#include "rpg/shops/shops.hpp"

#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <ostream>

namespace {
using namespace obskur;
namespace fs = std::filesystem;
using Json = nlohmann::json;

TEST_CASE("three regions agree across midnight in either travel order") {
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "region-clock";
    const auto fixtures = fs::path(OBSKUR_SOURCE_DIR) / "tests/fixtures";
    for (bool reverse : {false, true}) {
        CAPTURE(reverse);
        fs::remove_all(root);
        fs::create_directories(root / "tiled/prefabs");
        auto data = [&](const char* folder, const char* text) {
            const auto path = root / "data" / folder;
            fs::create_directories(path);
            std::ofstream(path / "records.json") << text;
        };
        data("npcs", R"({"porter":{"travelPrefab":"tiled/prefabs/Porter.json",
           "schedule":"16-24 tiled/a.tmj#from_b work, 0-8 tiled/b.tmj#from_b sleep, 8-16 tiled/c.tmj#from_b work"}})");
        data("quests", R"({"delivery":{"stages":"wait"}})");
        data("quest_stages", R"({"delivery.wait":{}})");
        std::ofstream(root / "tiled/prefabs/Porter.json")
            << R"({"components":{"Npc":{"def":"porter"}}})";
        std::ofstream(root / "tiled/prefabs/Mate.json")
            << R"({"components":{"PartyMember":{"key":"sedge","brain":""}}})";
        const std::string order = reverse ? "acb" : "abc";
        auto tiled = Json::parse(std::ifstream(fixtures / "tiled/warp_a.tmj"));
        auto& objects = tiled["layers"].back()["objects"];
        objects[2]["class"] = "Mate";
        for (std::size_t i = 0; i < order.size(); ++i) {
            objects[3]["properties"][0]["value"] = order.substr((i + 1) % 3, 1) + ".tmj";
            objects[3]["properties"][1]["value"] = "start";
            auto region = tiled;
            if (order[i] == 'c') {
                // A map can already contain the scheduled NPC. Even duplicate placements
                // should resolve to one actor and disappear when the party recruits them.
                auto porter = objects[2];
                porter["class"] = "Porter";
                for (int id : {5, 6}) {
                    porter["id"] = id;
                    region["layers"].back()["objects"].push_back(porter);
                }
                region["nextobjectid"] = 7;
            }
            std::ofstream(root / "tiled" / (order.substr(i, 1) + ".tmj")) << region;
        }
        auto engine = test::makeRenderEngine(glm::vec4{0, 0, 0, 1});
        REQUIRE(engine->assets().vfs().mount(fixtures));
        REQUIRE(engine->assets().vfs().mount(root));
        REQUIRE(engine->records().load(engine->assets().vfs()).empty());
        auto& scene = engine->scene();
        auto& reg = scene.registry();
        auto& world = engine->world();
        auto& env = scene.environment();
        world.setHour(23.75);
        env.dayMinutes = 0;
        REQUIRE(engine->loadMap("tiled/a.tmj", {.prefabFolder = "tiled/prefabs"}));
        REQUIRE_FALSE(reg.view<rpg::PartyMember>().empty());
        const auto mate = reg.view<rpg::PartyMember>().front();
        REQUIRE(mate != entt::null);
        const auto hero = scene.spawn();
        rpg::Party party(scene);
        REQUIRE(party.join(hero));
        REQUIRE(party.join(mate));
        REQUIRE(engine->placeAtSpawn(hero, "start"));
        REQUIRE(engine->quests().start("delivery"));
        REQUIRE(engine->quests().setDeadline("delivery", 0.25));

        auto actors = [&](bool here) {
            REQUIRE(reg.valid(mate));
            CHECK(reg.view<rpg::PartyMember>().size() == 2);
            CHECK(reg.get<rpg::PartyMember>(mate).key == "sedge");
            const auto npcs = reg.view<rpg::Npc>();
            REQUIRE(npcs.size() == (here ? 1u : 0u));
            if (here) {
                const auto npc = npcs.front();
                CHECK(reg.get<rpg::Npc>(npc).def == "porter");
                const auto& t = reg.get<scene::Transform>(npc);
                CHECK(glm::vec3(t.x, t.y, t.z) == *engine->spawnPoint("from_b"));
            }
            const auto before = here ? npcs.front() : entt::null;
            engine->updateSchedules(true);
            CHECK(npcs.size() == (here ? 1u : 0u));
            if (here) CHECK(npcs.front() == before);
        };
        auto cross = [&](char destination) {
            const auto warp = engine->mapInstance().warps.at(0);
            REQUIRE(engine->travel(warp.targetMap, warp.targetSpawn, std::nullopt));
            REQUIRE(engine->tiledMap()->path == std::string("tiled/") + destination + ".tmj");
            const auto& p = reg.get<scene::Transform>(mate);
            CHECK(glm::distance(glm::vec3(p.x, p.y, p.z), *engine->spawnPoint("start")) < 16.0f);
        };

        // Each shop has its own daily epoch. Spend both units before midnight.
        rpg::ItemDef gold, tea;
        gold.id = "gold";
        gold.category = "currency";
        tea.id = "tea";
        const auto items = rpg::ItemLibrary::build(std::vector{gold, tea}, {});
        REQUIRE(items);
        rpg::Inventory bag(8);
        auto shop = [&](char name, int take) {
            rpg::ShopDef def{std::string(1, name), "tea x2 restock 1d"};
            rpg::ShopService service{def, *items, world};
            const auto line = rpg::parseStock(def.stock)->front();
            if (take) {
                REQUIRE(service.stock(line) == 2);
                REQUIRE(service.trade(bag, "tea", take, true) == rpg::Trade::Bought);
            }
            CHECK(service.stock(line) == (take == 2 ? 0 : 1));
        };
        actors(true);
        shop('a', 2);
        for (int i : {1, 2}) {
            const char area = order[static_cast<std::size_t>(i)];
            cross(area);
            actors(false);
            shop(area, 2);
        }
        CHECK(engine->quests().state("delivery") == rpg::QuestState::Active);
        env.timeOfDay = 23.999f;
        env.dayMinutes = 1;
        REQUIRE(engine->step(1));
        env.dayMinutes = 0;
        CHECK(world.integer("clock.day") == 1);
        CHECK(engine->quests().state("delivery") == rpg::QuestState::Failed);
        actors(order.back() == 'b');
        for (int take : {1, 0}) {
            for (char area : order) {
                cross(area);
                actors(area == 'b');
                shop(area, take);
            }
        }
        env.timeOfDay = 8;
        REQUIRE(engine->step(1));
        actors(order.back() == 'c');
        CHECK(world.integer("clock.day") == 1);
        CHECK(bag.count("tea") == 9);

        if (order.back() != 'c') {
            cross('a');
            cross('c');
        }
        actors(true);
        const auto porter = reg.view<rpg::Npc>().front();
        REQUIRE(party.join(porter));
        reg.get<rpg::PartyMember>(porter).key = "porter";
        const auto start = order.find('c');
        for (std::size_t i = 1; i <= order.size(); ++i) {
            cross(order[(start + i) % order.size()]);
            REQUIRE(reg.view<rpg::Npc>().size() == 1);
            CHECK(reg.view<rpg::Npc>().front() == porter);
            CHECK(reg.view<rpg::PartyMember>().size() == 3);
        }
        const auto saved = engine->saveData();
        REQUIRE(engine->restoreData(saved));
        REQUIRE(reg.view<rpg::Npc>().size() == 1);
        const auto restored = reg.view<rpg::Npc>().front();
        REQUIRE(reg.all_of<rpg::PartyMember>(restored));
        CHECK(reg.get<rpg::PartyMember>(restored).key == "porter");
        CHECK(reg.view<rpg::PartyMember>().size() == 3);
        CHECK(engine->quests().state("delivery") == rpg::QuestState::Failed);
        shop('c', 0);
    }
    fs::remove_all(root);
}
} // namespace
