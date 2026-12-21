#include "core/local_file.hpp"
#include "gfx/texture_memory.hpp"
#include "render/atlas.hpp"
// Map travel (roadmap M13.5): warps, spawn placement, map metadata, the clock across maps and
// fast-travel locations, on the warp_a / warp_b fixtures.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "app/game_project.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/ai/steering.hpp"
#include "rpg/combat/hostility.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/items/equipment.hpp"
#include "rpg/items/items.hpp"
#include "rpg/party/party.hpp"
#include "rpg/project_runtime.hpp"
#include "rpg/quests/quests.hpp"
#include "rpg/shops/shops.hpp"
#include "rpg/state/reputation.hpp"
#include "rpg/stats/skills.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/player_control.hpp"
#include <SDL3/SDL_scancode.h>
#include <chrono>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <ostream>
#include <vector>

namespace {

const std::filesystem::path kFixtures =
    std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" / "fixtures";

glm::vec3 positionOf(obskur::Engine& engine, entt::entity e) {
    const auto& t = engine.scene().registry().get<obskur::scene::Transform>(e);
    return {t.x, t.y, t.z};
}

entt::entity findNamed(obskur::Engine& engine, std::string_view name) {
    for (const auto [e, n] : engine.scene().registry().view<obskur::scene::Name>().each()) {
        if (n.name == name) return e;
    }
    return entt::null;
}

void settle(obskur::Engine& engine) {
    for (int i = 0; i < 120 && engine.transitioning(); ++i) REQUIRE(engine.step(1));
    REQUIRE_FALSE(engine.transitioning());
}

} // namespace

TEST_CASE("Travel: a warp there and back keeps the chest open and the clock running") {
    using namespace obskur;
    auto engine = test::makeRenderEngine(glm::vec4{0.0f, 0.0f, 0.0f, 1.0f});
    REQUIRE(engine->assets().vfs().mount(kFixtures));
    REQUIRE(engine->loadMap("tiled/warp_a.tmj", {.prefabFolder = "tiled/prefabs"}));
    CHECK(engine->mapInfo().displayName == "map.yard");
    CHECK_FALSE(engine->mapInfo().indoor);
    REQUIRE(engine->mapInstance().warps.size() == 1);
    CHECK(engine->mapInstance().warps[0].targetMap == "tiled/warp_b.tmj");

    auto& reg = engine->scene().registry();
    const entt::entity hero = engine->scene().spawn();
    reg.emplace<obskur::physics::Body>(hero);
    reg.emplace<scene::PlayerControl>(hero);
    const entt::entity pet = engine->scene().spawn({-40.0f, -40.0f, 0.0f});
    rpg::Follower follow;
    follow.leader = hero;
    reg.emplace<rpg::Follower>(pet, follow);
    REQUIRE(engine->placeAtSpawn(hero, "start"));

    scene::Environment& env = engine->scene().environment();
    env.timeOfDay = 6.0f;
    env.dayMinutes = 1.0f; // 24 hours a minute: an hour every 2.5 seconds
    env.rain = 0.5f;
    REQUIRE(engine->step(2));
    // Standing at the start discovers its location.
    const auto locations = engine->discoveredLocations();
    REQUIRE(locations.size() == 1);
    CHECK(locations[0].map == "tiled/warp_a.tmj");
    CHECK(locations[0].spawn == "start");
    CHECK(locations[0].name == "loc.yard");

    // The chest is opened (a persistent field change).
    const entt::entity chest = findNamed(*engine, "chest");
    REQUIRE(chest != entt::null);
    REQUIRE(engine->world().setPersistentField(reg, chest, "Body", "height",
                                               scene::FieldValue::ofNumber(2.0)));
    const float hourBefore = env.timeOfDay;

    // Walking into the warp fades out to the cellar.
    engine->scene().teleport(hero, {72.0f, 24.0f, 0.0f});
    REQUIRE(engine->step(1));
    CHECK(engine->transitioning());
    settle(*engine);
    REQUIRE(engine->tiledMap() != nullptr);
    CHECK(engine->tiledMap()->path == "tiled/warp_b.tmj");
    CHECK(engine->mapInfo().displayName == "map.cellar");
    CHECK(engine->mapInfo().indoor);
    const glm::vec3 arrived = positionOf(*engine, hero);
    CHECK(arrived.x == doctest::Approx(24.0f));
    CHECK(arrived.y == doctest::Approx(24.0f));
    CHECK(glm::distance(positionOf(*engine, pet), arrived) < 16.0f); // the follower came along
    CHECK(env.music == "music/cellar.ogg");
    CHECK(env.rain == 0.0f); // no rain indoors
    CHECK(env.timeOfDay > hourBefore); // the clock ran on through the transition
    CHECK(engine->lastTravelMs() > 0.0);
    CHECK(engine->lastTravelMs() < 500.0); // §19
    MESSAGE("travel took " << engine->lastTravelMs() << " ms");

    // Standing still on arrival does not warp again.
    REQUIRE(engine->step(10));
    CHECK(engine->tiledMap()->path == "tiled/warp_b.tmj");

    // Back through the cellar's warp, which has no transition: the map changes at once.
    const float hourInCellar = env.timeOfDay;
    engine->scene().teleport(hero, {8.0f, 56.0f, 0.0f});
    REQUIRE(engine->step(1));
    CHECK_FALSE(engine->transitioning());
    CHECK(engine->tiledMap()->path == "tiled/warp_a.tmj");
    CHECK(positionOf(*engine, hero).x == doctest::Approx(40.0f));
    CHECK(positionOf(*engine, hero).y == doctest::Approx(72.0f));
    const entt::entity again = findNamed(*engine, "chest");
    REQUIRE(again != entt::null);
    CHECK(reg.get<obskur::physics::Body>(again).height == doctest::Approx(2.0f)); // still open
    CHECK(env.music.empty());    // the cellar's music stays in the cellar
    CHECK(env.rain == 0.5f);     // the weather is back outside
    CHECK(env.timeOfDay >= hourInCellar);
    CHECK(engine->world().hour().has_value());

    // Fast travel to the discovered location.
    REQUIRE(engine->fastTravel(engine->discoveredLocations()[0]));
    settle(*engine);
    CHECK(positionOf(*engine, hero).x == doctest::Approx(24.0f));
    CHECK(positionOf(*engine, hero).y == doctest::Approx(24.0f));
}

TEST_CASE("Travel: a missing map is refused and the current map stays") {
    using namespace obskur;
    auto engine = test::makeRenderEngine(glm::vec4{0.0f, 0.0f, 0.0f, 1.0f});
    REQUIRE(engine->assets().vfs().mount(kFixtures));
    REQUIRE(engine->loadMap("tiled/warp_a.tmj", {.prefabFolder = "tiled/prefabs"}));
    CHECK_FALSE(engine->travel("tiled/nowhere.tmj", "start"));
    CHECK_FALSE(engine->travel("tiled/nowhere.tmj", "start", std::nullopt));
    CHECK(engine->tiledMap()->path == "tiled/warp_a.tmj");
    CHECK_FALSE(engine->transitioning());
}

TEST_CASE("Travel: a companion from the map joins the party and comes along (M13.6)") {
    using namespace obskur;
    auto engine = test::makeRenderEngine(glm::vec4{0.0f, 0.0f, 0.0f, 1.0f});
    REQUIRE(engine->assets().vfs().mount(kFixtures));
    REQUIRE(engine->loadMap("tiled/warp_a.tmj", {.prefabFolder = "tiled/prefabs"}));
    auto& reg = engine->scene().registry();
    const entt::entity hero = engine->scene().spawn();
    reg.emplace<obskur::physics::Body>(hero);
    REQUIRE(engine->placeAtSpawn(hero, "start"));
    const entt::entity mate = findNamed(*engine, "chest"); // a map object that joins
    REQUIRE(mate != entt::null);
    rpg::Party party(engine->scene());
    REQUIRE(party.join(hero));
    REQUIRE(party.join(mate));
    CHECK(engine->players() == std::vector<entt::entity>{hero});

    REQUIRE(engine->travel("tiled/warp_b.tmj", "from_a", std::nullopt));
    REQUIRE(reg.valid(mate)); // kept, not destroyed with the map
    CHECK(glm::distance(positionOf(*engine, mate), positionOf(*engine, hero)) < 16.0f);
    CHECK_FALSE(reg.all_of<scene::PersistentId>(mate));

    // Back on its old map it is not there twice.
    REQUIRE(engine->travel("tiled/warp_a.tmj", "start", std::nullopt));
    REQUIRE(reg.valid(mate));
    int chests = 0;
    for (const auto [e, n] : reg.view<scene::Name>().each()) chests += n.name == "chest" ? 1 : 0;
    CHECK(chests == 1);
    CHECK(party.members().size() == 2);
}

TEST_CASE("golden: the minimap (M13.7)") {
    using namespace obskur;
    auto engine = test::makeRenderEngine({.clearColor = {0.11f, 0.09f, 0.16f, 1.0f},
                                          .window = {480, 270},
                                          .resolution = {240, 135},
                                          .scaleMode = ScaleMode::IntegerLetterbox});
    REQUIRE(engine->assets().vfs().mount(kFixtures));
    REQUIRE(engine->loadMap("tiled/two_level.tmj"));
    auto& reg = engine->scene().registry();
    const entt::entity hero = engine->scene().spawn({40.0f, 104.0f, 0.0f});
    reg.emplace<scene::PlayerControl>(hero);
    const entt::entity mate = engine->scene().spawn({24.0f, 120.0f, 0.0f});
    reg.emplace<rpg::PartyMember>(mate);
    const entt::entity grunt = engine->scene().spawn({88.0f, 104.0f, 0.0f});
    reg.emplace<rpg::Enemy>(grunt);
    const entt::entity far = engine->scene().spawn({2000.0f, 2000.0f, 0.0f});
    reg.emplace<rpg::Enemy>(far); // out of range and off the map: not shown

    REQUIRE(engine->step(1));
    CHECK_FALSE(engine->lastMinimap().drawn); // off by default
    MinimapDesc desc;
    desc.enabled = true;
    engine->setMinimap(desc);
    REQUIRE(engine->step(1));
    const MinimapReport& r = engine->lastMinimap();
    REQUIRE(r.drawn);
    CHECK(r.rect.right() == 240 - desc.margin.x);
    CHECK(r.rect.pos.y == desc.margin.y);
    CHECK(r.markers.size() == 3); // the enemy in range, the companion, the player
    // The player is the centre of the picture.
    CHECK(r.markers.back() == r.rect.pos + glm::ivec2(1) + desc.size / 2);
    const auto golden =
        test::checkGolden("minimap", engine->lastUi(), 0, test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
}

TEST_CASE("reputation alone upgrades old worlds and stages changes before replacing conditions") {
    using namespace obskur;
    namespace fs = std::filesystem;
    using Json = nlohmann::json;
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "standalone-standing";
    fs::remove_all(root);
    fs::create_directories(root / "data/factions");
    fs::create_directories(root / "data/standing_rules");
    std::ofstream(root / "data/factions/base.json") << R"({"guild":{}})";
    const auto file = root / "data/standing_rules/base.json";
    std::ofstream(file) << R"({"peace":{"faction":"guild"}})";
    const auto src = fs::path(OBSKUR_SOURCE_DIR);
    auto e = test::makeRenderEngine(
        {.window = {240, 135}, .resolution = {240, 135}, .prefPath = (root / "prefs").string()});
    REQUIRE(e->assets().vfs().mount(src / "assets"));
    REQUIRE(e->assets().vfs().mount(src / "tests/projects/minimal"));
    REQUIRE(e->assets().vfs().mount(root));
    auto manifest = parseManifest(*e->assets().vfs().readText("game.json"));
    REQUIRE(manifest);
    manifest->systems.reputation = true;
    std::string why;
    REQUIRE_MESSAGE(startProject(*e, *manifest, &why), why);
    REQUIRE(e->reputation());
    REQUIRE_FALSE(e->skills());
    auto& world = e->world();
    const auto peace = "modules.reputation.met.peace";
    CHECK(world.flag(peace));
    auto legacy = Json::parse(e->saveData());
    auto payload = Json::parse(legacy["world"].get<std::string>());
    payload["values"].erase(peace);
    legacy["world"] = payload.dump();
    REQUIRE(e->changeStanding("guild", -10));
    CHECK_FALSE(world.flag(peace));
    REQUIRE(e->restoreData(legacy.dump()));
    CHECK(world.flag(peace));
    auto edit = [&](const char* text) {
        const auto stamp = fs::last_write_time(file);
        std::ofstream(file) << text;
        fs::last_write_time(file, stamp + std::chrono::seconds(2));
        e->pollHotReload();
    };
    edit(R"({"peace":{"faction":"guild","minimum":10}})");
    CHECK_FALSE(e->records().lastIssues().empty());
    CHECK(world.flag(peace));
    edit(R"({"peace":{"faction":"guild"},"discount":{"faction":"guild","minimum":10}})");
    CHECK(e->records().lastIssues().empty());
    REQUIRE(e->changeStanding("guild", 10));
    CHECK(world.flag("modules.reputation.met.discount"));
    world.setFlag(peace, false);
    CHECK_FALSE(e->saveSlot("slot1"));
}

TEST_CASE("project actors rebuild navigation and sight while the party crosses both warps") {
    using namespace obskur;
    namespace fs = std::filesystem;
    using Json = nlohmann::json;
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "actor_project";
    fs::remove_all(root);
    fs::create_directories(root / "tiled/prefabs");
    auto data = [&](const char* folder, const char* text) {
        fs::create_directories(root / "data" / folder);
        std::ofstream(root / "data" / folder / "base.json") << text;
    };
    data("items",
         R"({"blade":{"slot":"weapon","modifiers":"attack +3"},"gold":{"category":"currency"}})");
    data("stats", R"({"attack":{"value":4},"hp":{"value":20,"resource":true,"deathAtZero":true}})");
    data("factions", R"({"party":{},"monsters":{}})");
    data("abilities", R"({"strike":{"effects":"area","power":125}})");
    data(
        "brains",
        R"({"guard":{"calm":"guard","combat":"none"},"rage":{"abilities":"strike 1"},"mate":{"combat":"none"}})");
    data(
        "enemies",
        R"({"warden":{"boss":true,"brain":"guard","phases":"0.5 rage","prefab":"tiled/prefabs/Guard.json"}})");
    data("encounters", R"({"watch":{"enemies":"warden 1","scaled":true,"levelOffset":2}})");
    std::ofstream(root / "tiled/prefabs/Hero.json")
        << R"({"components":{"Body":{"radius":1},"PlayerController":{},"Attacker":{},"Abilities":{"known":"strike","bindings":"attack strike"},"Faction":{"id":"party"}}})";
    std::ofstream(root / "tiled/prefabs/Mate.json")
        << R"({"components":{"Body":{"radius":1},"PartyMember":{"brain":"mate"}}})";
    std::ofstream(root / "tiled/prefabs/Watch.json")
        << R"({"components":{"Spawner":{"encounter":"watch"}}})";
    std::ofstream(root / "tiled/prefabs/Guard.json")
        << R"({"components":{"Perception":{"sightAngle":360},"Name":{"name":"Warden"}}})";
    auto cellar = Json::parse(std::ifstream(kFixtures / "tiled/warp_b.tmj"));
    // The travel metadata fixture names a fictional soundtrack.
    for (auto& property : cellar.at("properties"))
        if (property.at("name") == "music") property.at("value") = "";
    std::ofstream(root / "tiled/warp_b.tmj") << cellar.dump();
    auto map = Json::parse(std::ifstream(kFixtures / "tiled/warp_a.tmj"));
    auto& objects = map.at("layers").at(1).at("objects");
    objects.push_back(
        Json::parse(R"({"id":5,"name":"mate","class":"Mate","point":true,"x":16,"y":32})"));
    objects.push_back(
        Json::parse(R"({"id":6,"name":"watch","class":"Watch","point":true,"x":24,"y":48})"));
    map["layers"].push_back(Json::parse(
        R"({"id":3,"type":"objectgroup","class":"Collision","name":"Collision","objects":[
        {"id":7,"x":40,"y":12,"width":2,"height":46,"properties":[{"name":"zTop","type":"float","value":48}]}]})"));
    std::ofstream(root / "tiled/warp_a.tmj") << map.dump();
    auto manifest = parseManifest(
        R"({"startMap":"tiled/warp_a.tmj","prefabs":"tiled/prefabs","startSpawn":"start",
    "player":"tiled/prefabs/Hero.json","systems":{"stats":true,"combat":true,"statuses":true,"actors":true}})");
    REQUIRE(manifest);
    struct Events {
        int lost = 0, phases = 0;
        entt::entity guard = entt::null;
        void onLost(const rpg::LostSight& event) {
            if (event.perceiver == guard) ++lost;
        }
        void onPhase(const rpg::BossPhase&) { ++phases; }
    } events;
    auto engine = test::makeRenderEngine(
        {.window = {240, 135}, .resolution = {240, 135}, .prefPath = (root / "prefs").string()});
    REQUIRE(engine->assets().vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "assets"));
    REQUIRE(engine->assets().vfs().mount(kFixtures));
    REQUIRE(engine->assets().vfs().mount(root));
    auto& scene = engine->scene();
    auto& reg = scene.registry();
    std::string why;
    SUBCASE("a native scheduler cannot register the same listeners twice") {
        scene.systems().add(scene::Phase::Ai, "brains", [](scene::SystemContext&) {});
        CHECK_FALSE(startProject(*engine, *manifest, &why));
        CHECK(why.find("existing system: brains") != std::string::npos);
        CHECK_FALSE(engine->tiledMap());
    }
    SUBCASE("a malformed companion cannot enter the party") {
        std::ofstream(root / "tiled/prefabs/Mate.json")
            << R"({"components":{"PartyMember":{"brain":"absent"}}})";
        CHECK_FALSE(startProject(*engine, *manifest, &why));
        CHECK(why.find("unknown brain absent") != std::string::npos);
        CHECK_FALSE(engine->projectActors());
    }
    SUBCASE("disabled reputation refuses to discard old standing") {
        REQUIRE_MESSAGE(startProject(*engine, *manifest, &why), why);
        CHECK_FALSE(engine->reputation());
        CHECK_FALSE(engine->changeStanding("party", 1));
        auto bad = Json::parse(engine->saveData());
        auto payload = Json::parse(bad["world"].get<std::string>());
        payload["values"]["modules.reputation.score.party"] = 20;
        bad["world"] = payload.dump();
        CHECK_FALSE(engine->restoreData(bad.dump()));
    }
    SUBCASE("the ferry dispute changes a companion, vendor, quest and regional visitor") {
        bool paid = false;
        SUBCASE("pay the ferrymen") {
            paid = true;
        }
        SUBCASE("seize the wages then repay the council") {
            paid = false;
        }
        manifest->systems.reputation = true;
        data("factions", R"({"party":{},"monsters":{},"guild":{"neutral":"party"}})");
        data("standing_rules", R"({
            "welcome":{"faction":"guild","minimum":0,"visitor":"ferryman"},
            "endorsed":{"faction":"guild","minimum":10},
            "loyal":{"faction":"guild","minimum":0,"companion":"sedge",
                "approval":"We made peace.","objection":"That was their pay!"}})");
        data("npcs", R"({"ferryman":{"travelPrefab":"tiled/prefabs/Ferry.json",
           "story":"reputation/dispute.ink.json","knot":"report",
           "schedule":"0-24 tiled/warp_a.tmj#from_b work"}})");
        data("shops", R"({"dock":{"stock":"blade x1 if flag:modules.reputation.met.endorsed"}})");
        data("quests", R"({"ferry":{"stages":"wages,report"}})");
        data("quest_stages",
             R"({"ferry.wages":{"objectives":"flag modules.reputation.met.endorsed"},
            "ferry.report":{"objectives":"talk ferryman"}})");
        std::ofstream(root / "tiled/prefabs/Ferry.json")
            << R"({"components":{"Npc":{"def":"ferryman"}}})";
        std::ofstream(root / "tiled/prefabs/Mate.json")
            << R"({"components":{"Body":{"radius":1},"PartyMember":{"key":"sedge","brain":"mate"}}})";
        REQUIRE_MESSAGE(startProject(*engine, *manifest, &why), why);
        REQUIRE(engine->reputation());
        auto& world = engine->world();
        auto standing = [&] { return engine->reputation()->standing(world, "guild").value(); };
        auto hero = [&] { return engine->projectActors()->party.leader(); };
        auto mate = [&] {
            for (auto [e, member] : reg.view<rpg::PartyMember>().each())
                if (member.key == "sedge") return e;
            return entt::entity(entt::null);
        };
        auto visitor = [&] { return findNamed(*engine, "ferryman"); };
        auto stock = [&] {
            const auto& shop = *engine->records().find<rpg::ShopDef>("dock");
            rpg::ShopService service{shop, *engine->projectActors()->definitions.items, world};
            return service.stock(rpg::parseStock(shop.stock)->front());
        };
        REQUIRE(reg.valid(visitor()));
        REQUIRE(reg.valid(mate()));
        REQUIRE(engine->quests().start("ferry"));
        CHECK_FALSE(engine->changeStanding("missing", 10));
        CHECK(standing() == 0);
        CHECK(stock() == 0);
        auto& dialogue = engine->dialogue();
        DialogueRequest choice;
        choice.speaker = visitor();
        choice.listener = hero();
        choice.story = "reputation/dispute.ink.json";
        choice.knot = paid ? "pay" : "seize";
        REQUIRE(dialogue.start(choice));
        CHECK(standing() == (paid ? 10 : -20));
        CHECK(dialogue.view().text.find(paid ? "10" : "-20") != std::string::npos);
        REQUIRE(reg.valid(visitor()));
        dialogue.end();
        REQUIRE(engine->step(2));
        CHECK(reg.valid(visitor()) == paid);
        CHECK(stock() == (paid ? 1 : 0));
        if (!paid) {
            REQUIRE(reg.all_of<rpg::Bark>(mate()));
            CHECK(reg.get<rpg::Bark>(mate()).text == "That was their pay!");
        }
        REQUIRE(engine->travel("tiled/warp_b.tmj", "from_a", std::nullopt));
        CHECK_FALSE(reg.valid(visitor()));
        reg.emplace<rpg::Provoked>(mate(), hero());
        REQUIRE(engine->saveSlot("slot1"));
        const auto saved = Json::parse(engine->saveData());
        auto broken = saved;
        auto payload = Json::parse(broken["world"].get<std::string>());
        payload["values"]["modules.reputation.score.guild"] = 999;
        broken["world"] = payload.dump();
        CHECK_FALSE(engine->restoreData(broken.dump()));
        CHECK(standing() == (paid ? 10 : -20));
        REQUIRE(engine->changeStanding("guild", paid ? -30 : 30));
        REQUIRE(engine->loadSlot("slot1"));
        REQUIRE(reg.valid(mate()));
        CHECK_FALSE(reg.all_of<rpg::Provoked>(mate()));
        REQUIRE(engine->travel("tiled/warp_a.tmj", "from_b", std::nullopt));
        CHECK(standing() == (paid ? 10 : -20));
        CHECK(engine->reputation()->reaction(world, "sedge") ==
              (paid ? "We made peace." : "That was their pay!"));
        CHECK(reg.valid(visitor()) == paid);
        CHECK(stock() == (paid ? 1 : 0));
        if (!paid) {
            CHECK(engine->quests().stage("ferry") == "wages");
            DialogueRequest request;
            request.story = "reputation/dispute.ink.json";
            request.knot = "repay";
            request.listener = hero();
            REQUIRE(dialogue.start(request));
            dialogue.end();
            REQUIRE(engine->step(2));
            REQUIRE(reg.all_of<rpg::Bark>(mate()));
            CHECK(reg.get<rpg::Bark>(mate()).text == "We made peace.");
        }
        CHECK(standing() == 10);
        CHECK(engine->quests().stage("ferry") == "report");
        REQUIRE(reg.valid(visitor()));
        CHECK(reg.view<rpg::Npc>().size() == 1);
        CHECK(stock() == 1);
        REQUIRE(dialogue.talk(visitor(), hero()));
        CHECK(dialogue.view().text.find("ferry is yours") != std::string::npos);
        dialogue.end();
        REQUIRE(engine->step(2));
        CHECK(engine->quests().state("ferry") == rpg::QuestState::Completed);
    }
    SUBCASE("skills survive travel and reload with equipment and upgrade a pre-skills save") {
        manifest->systems.skills = true;
        data(
            "skills",
            R"({"aim":{"stat":"attack","bonus":2},"focus":{"stat":"hp","bonus":4,"prerequisites":"aim"}})");
        REQUIRE_MESSAGE(startProject(*engine, *manifest, &why), why);
        REQUIRE(engine->step(4));
        auto hero = [&] { return engine->projectActors()->party.leader(); };
        auto stats = [&]() -> rpg::StatBlock& { return reg.get<rpg::Stats>(hero()).block; };
        auto& gear = reg.emplace<rpg::Equipment>(hero());
        REQUIRE(rpg::equip(*engine->projectActors()->definitions.items, gear, "blade", nullptr,
                           &stats()) == rpg::EquipResult::Equipped);
        REQUIRE(stats().addExperience(200, rpg::Progression{}) == 2);
        auto legacy = Json::parse(engine->saveData());
        REQUIRE_FALSE(legacy["party"][0].contains("modules"));
        legacy["version"] = 2;
        legacy.erase("encounters");
        REQUIRE(engine->restoreData(legacy.dump()));
        REQUIRE(engine->skills());
        CHECK(engine->skills()->available(stats()).value() == 2);
        CHECK(stats().get("attack") == 7);
        REQUIRE(engine->skills()->learn(stats(), "aim") == rpg::SkillResult::Changed);
        REQUIRE(engine->skills()->learn(stats(), "focus") == rpg::SkillResult::Changed);
        stats().heal("hp", 4);
        REQUIRE(engine->saveSlot("slot1"));
        const auto saved = Json::parse(engine->saveData());
        REQUIRE(saved.at("party")[0].at("modules").at("skills") == Json::array({"aim", "focus"}));
        CHECK_FALSE(saved.at("party")[1].contains("modules"));
        for (const auto& modules : {"[]", R"({"missing":[]})", R"({"skills":42})",
                                    R"({"skills":[5]})", R"({"skills":["aim","aim"]})",
                                    R"({"skills":["focus"]})", R"({"skills":["absent"]})"}) {
            auto bad = saved;
            bad["party"][0]["modules"] = Json::parse(modules);
            CHECK_FALSE(engine->restoreData(bad.dump()));
        }
        auto bad = saved;
        bad["party"][0]["mods"].push_back({"attack", 0, 2, "modules.skills/aim", -1});
        CHECK_FALSE(engine->restoreData(bad.dump()));
        bad = saved;
        bad["party"][0]["level"] = 2;
        CHECK_FALSE(engine->restoreData(bad.dump()));
        CHECK(stats().get("attack") == 9);
        stats().setLevel(2);
        CHECK_FALSE(engine->saveSlot("slot1"));
        stats().setLevel(3);
        REQUIRE(engine->travel("tiled/warp_b.tmj", "from_a", std::nullopt));
        CHECK(engine->skills()->learned(stats(), "focus"));
        CHECK(stats().get("attack") == 9);
        for (int attempt = 0; attempt < 2; ++attempt) {
            REQUIRE(engine->loadSlot("slot1"));
            REQUIRE(engine->skills());
            CHECK(stats().get("attack") == 9);
            CHECK(stats().current("hp") == 24);
            CHECK(engine->skills()->available(stats()).value() == 0);
        }
        auto edit = [&](const char* text) {
            const auto path = root / "data/skills/base.json";
            auto time = fs::last_write_time(path);
            data("skills", text);
            fs::last_write_time(path, time + std::chrono::seconds(2));
            engine->pollHotReload();
        };
        edit(
            R"({"aim":{"stat":"attack","bonus":8},"focus":{"stat":"hp","bonus":4,"prerequisites":"aim"}})");
        REQUIRE_FALSE(engine->records().lastIssues().empty());
        CHECK(engine->skills()->find("aim")->bonus == 2);
        CHECK(engine->skills()->refund(stats(), "focus") == rpg::SkillResult::Changed);
        CHECK(stats().current("hp") == 20);
        CHECK(engine->skills()->refund(stats(), "aim") == rpg::SkillResult::Changed);
        CHECK(stats().get("attack") == 7);
        edit(R"({"aim":{"stat":"attack","bonus":3}})");
        REQUIRE(engine->records().lastIssues().empty());
        CHECK(engine->skills()->learn(stats(), "aim") == rpg::SkillResult::Changed);
        CHECK(stats().get("attack") == 10);
    }
    SUBCASE("disabled skills cannot silently discard a save namespace") {
        REQUIRE_MESSAGE(startProject(*engine, *manifest, &why), why);
        REQUIRE_FALSE(engine->skills());
        auto doc = Json::parse(engine->saveData());
        doc["party"][0]["modules"]["skills"] = Json::array({"aim"});
        CHECK_FALSE(engine->restoreData(doc.dump()));
    }
    SUBCASE("campaign checkpoints restore only survivors and never replay the first reward") {
        data("encounters", R"({"watch":{"enemies":"warden 1","min":2,"max":2}})");
        REQUIRE_MESSAGE(startProject(*engine, *manifest, &why), why);
        REQUIRE(engine->step(4));
        auto spawner = [&] {
            auto e = findNamed(*engine, "watch");
            REQUIRE(reg.valid(e));
            return e;
        };
        const auto start = reg.get<rpg::Spawner>(spawner()).alive;
        REQUIRE(start.size() == 2);
        struct Reward {
            Engine& owner;
            void credit(const rpg::EnemyDefeated&) { owner.world().add("coins", 7); }
        } reward{*engine};
        scene.events().sink<rpg::EnemyDefeated>().connect<&Reward::credit>(reward);
        scene.events().sink<rpg::BossPhase>().connect<&Events::onPhase>(events);
        reg.get<rpg::Stats>(start[0]).block.damage("hp", 100);
        reg.get<rpg::Stats>(start[1]).block.damage("hp", 12);
        REQUIRE(engine->step(6));
        REQUIRE(engine->world().integer("coins") == 7);
        REQUIRE(events.phases == 1);
        engine->setScriptResume("watch.second");
        REQUIRE(engine->saveSlot("slot1"));
        const auto pos = positionOf(*engine, start[1]);
        const auto saved = Json::parse(engine->saveData());
        REQUIRE(saved.at("encounters").size() == 1);
        const auto& row = saved.at("encounters").at(0);
        REQUIRE(row.at("alive").size() == 1);
        for (auto field : {"level", "phase", "health", "position", "enemy"}) {
            auto bad = saved;
            bad["encounters"][0]["alive"][0][field] = -1;
            CHECK_FALSE(engine->restoreData(bad.dump()));
        }
        auto bad = saved;
        bad["encounters"][0]["alive"][0]["level"] = UINT64_MAX;
        CHECK_FALSE(engine->restoreData(bad.dump()));
        bad = saved;
        bad["encounters"].push_back(row);
        CHECK_FALSE(engine->restoreData(bad.dump()));
        bad = saved;
        bad["encounters"][0]["object"] = 99;
        CHECK_FALSE(engine->restoreData(bad.dump()));
        bad = saved;
        bad["encounters"][0]["wait"] = -1;
        CHECK_FALSE(engine->restoreData(bad.dump()));
        bad = saved;
        bad["encounters"][0]["alive"][0]["enemy"] = "removed";
        CHECK_FALSE(engine->restoreData(bad.dump()));
        REQUIRE(reg.valid(start[1]));
        engine->setScriptResume("");
        CHECK(engine->scriptResume().empty());
        REQUIRE(engine->saveSlot("slot1"));
        std::ofstream(root / "prefs/slot1.json") << "{";
        for (int i = 0; i < 2; ++i) {
            REQUIRE(engine->loadSlot("slot1"));
            REQUIRE(engine->scriptResume() == "watch.second");
            const auto& alive = reg.get<rpg::Spawner>(spawner()).alive;
            REQUIRE(alive.size() == 1);
            const auto boss = alive.front();
            CHECK(positionOf(*engine, boss) == pos);
            CHECK(reg.get<rpg::Stats>(boss).block.current("hp") == 8);
            CHECK(reg.get<rpg::Boss>(boss).phase == 1);
            CHECK(reg.get<rpg::Brain>(boss).def == "rage");
            REQUIRE(engine->step(4));
            CHECK(events.phases == 1);
            CHECK(engine->world().integer("coins") == 7);
            CHECK(reg.view<rpg::Enemy>().size() == 1);
        }
        const auto last = reg.get<rpg::Spawner>(spawner()).alive.front();
        reg.get<rpg::Stats>(last).block.damage("hp", 100);
        REQUIRE(engine->step(6));
        REQUIRE(engine->world().integer("coins") == 14);
        REQUIRE(engine->saveSlot("slot2"));
        REQUIRE(engine->loadSlot("slot2"));
        REQUIRE(engine->step(6));
        CHECK(reg.view<rpg::Enemy>().empty());
        CHECK(engine->world().integer("coins") == 14);
        scene.events().sink<rpg::EnemyDefeated>().disconnect<&Reward::credit>(reward);
        scene.events().sink<rpg::BossPhase>().disconnect<&Events::onPhase>(events);
    }
    SUBCASE("a defeated boss and equipped party survive a save before the first warp") {
        REQUIRE_MESSAGE(startProject(*engine, *manifest, &why), why);
        REQUIRE(engine->step(4));
        const auto count = scene.systems().size();
        const auto boss = findNamed(*engine, "Warden");
        REQUIRE(reg.valid(boss));
        reg.get<rpg::Stats>(boss).block.damage("hp", 100);
        REQUIRE(engine->step(5));
        auto hero = engine->projectActors()->party.leader();
        auto mate = findNamed(*engine, "mate");
        REQUIRE(reg.valid(mate));
        const auto mateKey = reg.get<rpg::PartyMember>(mate).key;
        REQUIRE_FALSE(mateKey.empty());
        auto& stats = reg.get<rpg::Stats>(hero).block;
        auto& gear = reg.emplace<rpg::Equipment>(hero);
        REQUIRE(rpg::equip(*engine->projectActors()->definitions.items, gear, "blade", nullptr,
                           &stats) == rpg::EquipResult::Equipped);
        CHECK(stats.get("attack") == 7);
        engine->inputDevices().keyDown(SDL_SCANCODE_J);
        REQUIRE(engine->step(1));
        engine->inputDevices().keyUp(SDL_SCANCODE_J);
        auto& abilities = reg.get<rpg::Abilities>(hero);
        REQUIRE(abilities.current == "strike");
        const auto left = abilities.cooldowns.at("strike");
        REQUIRE(engine->saveSlot("slot1"));
        auto doc = Json::parse(std::ifstream(root / "prefs/slot1.json"));
        auto& currentKey = reg.get<rpg::PartyMember>(mate).key;
        currentKey = reg.get<rpg::PartyMember>(hero).key;
        CHECK_FALSE(engine->saveSlot("slot1"));
        currentKey = mateKey;
        REQUIRE(doc.at("party").size() == 2);
        // The serialized order is not the leadership or the entity id.
        std::swap(doc["party"][0], doc["party"][1]);
        auto broken = doc;
        broken["party"][0] = broken["party"][1];
        CHECK_FALSE(engine->restoreData(broken.dump()));
        broken = doc;
        broken["leader"] = "absent";
        CHECK_FALSE(engine->restoreData(broken.dump()));
        broken = doc;
        broken["party"][1]["gear"]["weapon"] = "removed";
        CHECK_FALSE(engine->restoreData(broken.dump()));
        broken = doc;
        broken["party"][1]["cooldowns"]["lost"] = 1;
        CHECK_FALSE(engine->restoreData(broken.dump()));
        CHECK(reg.valid(hero));
        CHECK(reg.valid(mate));
        CHECK(stats.get("attack") == 7);
        for (int attempt = 0; attempt < 2; ++attempt) {
            if (attempt == 0) {
                REQUIRE(engine->restoreData(doc.dump()));
            } else {
                REQUIRE(engine->loadSlot("slot1"));
            }
            auto* runtime = engine->projectActors();
            REQUIRE(runtime);
            REQUIRE(runtime->brains.grid());
            REQUIRE(runtime->party.members().size() == 2);
            hero = runtime->party.leader();
            mate = findNamed(*engine, "mate");
            REQUIRE(reg.valid(mate));
            CHECK(reg.get<rpg::PartyMember>(mate).key == mateKey);
            CHECK(reg.get<rpg::Follower>(mate).leader == hero);
            CHECK(reg.get<rpg::Abilities>(hero).current.empty());
            CHECK(reg.get<rpg::Abilities>(hero).cooldowns.at("strike") == doctest::Approx(left));
            CHECK(reg.get<rpg::Attacker>(hero).power == 100);
            CHECK(reg.get<rpg::Equipment>(hero).item("weapon") == "blade");
            CHECK(reg.get<rpg::Stats>(hero).block.get("attack") == 7);
            REQUIRE(engine->step(4));
            CHECK(reg.view<rpg::Enemy>().empty());
            CHECK(reg.view<rpg::Follower>().size() == 1);
            CHECK(scene.systems().size() == count);
        }
    }
    SUBCASE("failed live edits retain compiled combat and the next valid edit updates it") {
        REQUIRE_MESSAGE(startProject(*engine, *manifest, &why), why);
        REQUIRE(engine->step(4));
        const auto count = scene.systems().size();
        auto hero = engine->projectActors()->party.leader();
        const auto* library = engine->hud().abilities;
        REQUIRE(library);
        auto change = [&](const char* folder, const char* text) {
            const auto path = root / "data" / folder / "base.json";
            auto time = fs::last_write_time(path);
            data(folder, text);
            fs::last_write_time(path, time + std::chrono::seconds(2));
            engine->pollHotReload();
        };
        change("abilities", R"({"strike":{"effects":"area","cost":"bad 5"}})");
        CHECK_FALSE(engine->records().lastIssues().empty());
        CHECK(engine->hud().abilities == library);
        CHECK(engine->records().find<rpg::AbilityDef>("strike")->cost.empty());
        change("abilities", R"({"strike":{"effects":"area","cooldown":3}})");
        CHECK(engine->records().lastIssues().empty());
        REQUIRE(engine->hud().abilities->find("strike"));
        CHECK(engine->hud().abilities->find("strike")->def.cooldown == 3);
        auto& bag = reg.get_or_emplace<rpg::Inventory>(hero);
        REQUIRE(bag.fromJson(R"({"slots":[["blade",2]],"purse":{"gold":5}})"));
        const auto before = bag.toJson();
        for (const auto* edit :
             {R"({"blade":{"slot":"weapon","stackSize":1},"gold":{"category":"currency"}})",
              R"({"blade":{"slot":"weapon","category":"currency"},"gold":{"category":"currency"}})",
              R"({"blade":{"slot":"weapon"},"gold":{"category":"misc"}})",
              R"({"blade":{"slot":"weapon"}})", R"({"gold":{"category":"currency"}})"}) {
            CAPTURE(std::string(edit));
            change("items", edit);
            CHECK_FALSE(engine->records().lastIssues().empty());
            CHECK(bag.toJson() == before);
        }
        change("items",
               R"({"blade":{"slot":"weapon","stackSize":2},"gold":{"category":"currency"}})");
        CHECK(engine->records().lastIssues().empty());
        CHECK(bag.toJson() == before);
        auto& equipped = reg.emplace<rpg::Equipment>(hero);
        equipped.items["weapon"] = "blade";
        change("items", R"({"blade":{"slot":"head"},"gold":{"category":"currency"}})");
        REQUIRE_FALSE(engine->records().lastIssues().empty());
        CHECK(engine->records().find<rpg::ItemDef>("blade")->slot == "weapon");
        change(
            "items",
            R"({"blade":{"slot":"weapon","modifiers":"attack +3"},"gold":{"category":"currency"}})");
        CHECK(engine->records().lastIssues().empty());
        change("encounters", "{}");
        CHECK_FALSE(engine->records().lastIssues().empty());
        CHECK(engine->records().find<rpg::EncounterDef>("watch"));
        engine->inputDevices().keyDown(SDL_SCANCODE_J);
        REQUIRE(engine->step(1));
        engine->inputDevices().keyUp(SDL_SCANCODE_J);
        CHECK(reg.get<rpg::Abilities>(hero).cooldowns.at("strike") > 2.9f);
        CHECK(scene.systems().size() == count);
    }
    SUBCASE("map ownership, visibility and phase events") {
        REQUIRE_MESSAGE(startProject(*engine, *manifest, &why), why);
        auto* actors = engine->projectActors();
        REQUIRE(actors);
        REQUIRE(actors->brains.grid());
        const rpg::NavCell doorway{{2, 2}, 0};
        CHECK_FALSE(actors->brains.grid()->walkable(doorway));
        const auto count = scene.systems().size();
        const auto ai = scene.systems().names(scene::Phase::Ai);
        CHECK(std::ranges::find(ai, "perception") < std::ranges::find(ai, "brains"));
        auto hero = actors->party.leader();
        auto mate = findNamed(*engine, "mate");
        REQUIRE(reg.valid(hero));
        REQUIRE(reg.valid(mate));
        REQUIRE(actors->party.members().size() == 2);
        REQUIRE(reg.all_of<rpg::Stats, rpg::Statuses, rpg::Follower, rpg::Brain>(mate));
        CHECK(reg.get<rpg::Follower>(mate).leader == hero);
        scene.events().sink<rpg::BossPhase>().connect<&Events::onPhase>(events);
        scene.events().sink<rpg::LostSight>().connect<&Events::onLost>(events);
        REQUIRE(engine->step(4));
        auto boss = findNamed(*engine, "Warden");
        REQUIRE(reg.valid(boss));
        events.guard = boss;
        CHECK(reg.get<rpg::Faction>(mate).id == "party");
        REQUIRE(reg.all_of<rpg::Boss, rpg::Stats, rpg::Statuses, rpg::Abilities>(boss));
        CHECK(reg.get<rpg::Abilities>(boss).known == "strike");
        CHECK(reg.get<rpg::Enemy>(boss).level == 3);
        CHECK(reg.get<rpg::Perception>(boss).sees);
        scene.teleport(hero, {56, 24, 0});
        scene.teleport(mate, {54, 28, 0});
        REQUIRE(engine->step(3));
        CHECK_FALSE(reg.get<rpg::Perception>(boss).sees);
        CHECK(events.lost == 1);
        reg.get<rpg::Stats>(boss).block.damage("hp", 12);
        REQUIRE(engine->step(10));
        CHECK(events.phases == 1);
        CHECK(reg.get<rpg::Brain>(boss).def == "rage");
        CHECK(reg.get<rpg::Boss>(boss).phase == 1);
        scene.teleport(hero, {24, 38, 0});
        REQUIRE(engine->step(4));
        CHECK(reg.get<rpg::Abilities>(boss).current == "strike");
        REQUIRE(engine->lastHud().boss);
        CHECK(*engine->lastHud().boss == doctest::Approx(0.4));
        for (int trip = 0; trip < 2; ++trip) {
            scene.teleport(hero, {72, 24, 0});
            REQUIRE(engine->step(1));
            settle(*engine);
            REQUIRE(engine->tiledMap()->path == "tiled/warp_b.tmj");
            CHECK(reg.view<rpg::Enemy>().empty());
            REQUIRE(reg.valid(mate));
            CHECK(glm::distance(positionOf(*engine, mate), positionOf(*engine, hero)) < 16.0f);
            REQUIRE(actors->brains.grid());
            CHECK(actors->brains.grid()->size() == scene.map().size());
            CHECK(actors->brains.grid()->walkable(doorway));
            scene.teleport(hero, {8, 56, 0});
            REQUIRE(engine->step(1));
            REQUIRE(engine->tiledMap()->path == "tiled/warp_a.tmj");
            REQUIRE(engine->step(3));
            REQUIRE(reg.valid(mate));
            CHECK(actors->party.members().size() == 2);
            CHECK(reg.view<rpg::Follower>().size() == 1);
            CHECK(reg.view<rpg::Enemy>().size() == 1);
            CHECK(scene.systems().size() == count);
            CHECK_FALSE(actors->brains.grid()->walkable(doorway));
            CHECK(events.phases == 1);
            REQUIRE(reg.valid(findNamed(*engine, "Warden")));
        }
    }
}

TEST_CASE("texture memory stabilises across repeated map loads and unloads") {
    auto engine = obskur::test::makeRenderEngine(glm::vec4{0, 0, 0, 1});
    REQUIRE(engine->assets().vfs().mount(kFixtures));
    const auto& memory = obskur::gfx::textureMemory();
    auto visit = [&] {
        for (auto* path : {"tiled/warp_a.tmj", "tiled/warp_b.tmj"}) {
            REQUIRE(engine->loadMap(path, {.prefabFolder = "tiled/prefabs"}));
            engine->assets().waitAll();
            REQUIRE(engine->step(1));
        }
    };
    visit();
    visit();
    const auto groups = memory.byGroup;
    const auto count = memory.live.size();
    const auto slots = engine->atlas().regionCount();
    for (int i = 0; i < 4; ++i) {
        visit();
        CHECK(engine->atlas().regionCount() == slots);
        CHECK(memory.byGroup == groups);
        CHECK(memory.live.size() == count);
    }
}

namespace {
void finishPreparation(obskur::Engine& engine) {
    using State = obskur::Engine::TravelState;
    // Deliver map, prefabs and their assets separately without advancing the simulation.
    for (int i = 0; i < 3 && engine.travelState() == State::Loading; ++i) {
        engine.assets().waitAll();
        REQUIRE(engine.step(0));
    }
    REQUIRE(engine.travelState() != State::Loading);
}
} // namespace

TEST_CASE("Travel: missing spawns preserve the live map, party and autosave") {
    using namespace obskur;
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "travel_missing_spawn";
    fs::remove_all(root);
    fs::create_directories(root);
    auto engine = test::makeRenderEngine({.prefPath = root.string()});
    REQUIRE(engine->assets().vfs().mount(kFixtures));
    REQUIRE(engine->loadMap("tiled/warp_a.tmj", {.prefabFolder = "tiled/prefabs"}));
    auto& reg = engine->scene().registry();
    const auto chest = findNamed(*engine, "chest");
    REQUIRE(reg.valid(chest));
    const auto hero = engine->scene().spawn();
    reg.emplace<physics::Body>(hero);
    reg.emplace<scene::PlayerControl>(hero);
    REQUIRE(engine->placeAtSpawn(hero, "start"));
    REQUIRE(engine->step(1));
    const auto before = positionOf(*engine, hero);
    engine->enableAutosave(true);
    REQUIRE(engine->saveSlot("autosave"));
    const auto file = root / "autosave.json";
    const auto saved = readLocalText(file);
    REQUIRE(saved);
    REQUIRE(engine->prepareTravel("tiled/warp_b.tmj", "from_a"));
    finishPreparation(*engine);
    REQUIRE(engine->travelState() == Engine::TravelState::Ready);

    auto expected = Engine::TravelState::Ready;
    SUBCASE("named marker") {
        CHECK_FALSE(engine->travel("tiled/warp_b.tmj", "missing", std::nullopt));
    }
    SUBCASE("default marker on a map without spawns") {
        CHECK_FALSE(engine->travel("tiled/two_level.tmj", "", std::nullopt));
    }
    SUBCASE("a fade reports failure at the midpoint") {
        REQUIRE(engine->travel("tiled/warp_b.tmj", "missing"));
        expected = Engine::TravelState::Idle; // Starting any transition cancels preparation.
        settle(*engine);
    }
    CHECK(engine->tiledMap()->path == "tiled/warp_a.tmj");
    CHECK(reg.valid(chest));
    REQUIRE(reg.valid(hero));
    CHECK(positionOf(*engine, hero) == before);
    CHECK(engine->travelState() == expected);
    CHECK(readLocalText(file) == saved);
    CHECK_FALSE(fs::exists(root / "autosave.json.bak1"));
    REQUIRE(engine->travel("tiled/warp_b.tmj", "", std::nullopt));
    CHECK(engine->tiledMap()->path == "tiled/warp_b.tmj");
    CHECK(positionOf(*engine, hero) == engine->spawnPoint("from_a"));
    CHECK(engine->travelState() == Engine::TravelState::Idle);
    CHECK(readLocalText(root / "autosave.json.bak1") == saved);
}

TEST_CASE("Prepared travel: replacement, cancellation and commit respect fixed steps") {
    using namespace obskur;
    using State = Engine::TravelState;
    auto engine = test::makeRenderEngine(glm::vec4{0, 0, 0, 1});
    auto& assets = engine->assets();
    REQUIRE(assets.vfs().mount(kFixtures));
    REQUIRE(engine->loadMap("tiled/warp_a.tmj", {.prefabFolder = "tiled/prefabs"}));
    auto& scene = engine->scene();
    auto& reg = scene.registry();
    const auto chest = findNamed(*engine, "chest");
    REQUIRE(reg.valid(chest));
    const auto hero = scene.spawn();
    reg.emplace<physics::Body>(hero);
    reg.emplace<scene::PlayerControl>(hero);
    REQUIRE(engine->placeAtSpawn(hero, "start"));
    REQUIRE(engine->step(1));
    const auto bodies = scene.physics().bodyCount();
    const auto live = assets.liveCount();
    CHECK(engine->travelState() == State::Idle);
    CHECK_FALSE(engine->queuePreparedTravel());

    // Reverse twice before a delivery. Reused asset IDs must ignore the old job.
    REQUIRE(engine->prepareTravel("tiled/warp_b.tmj", "from_a"));
    CHECK_FALSE(engine->queuePreparedTravel());
    REQUIRE(engine->prepareTravel("tiled/warp_a.tmj", "from_b"));
    REQUIRE(engine->prepareTravel("tiled/warp_b.tmj", "from_a"));
    engine->cancelPreparedTravel();
    assets.waitAll();
    REQUIRE(engine->step(1));
    CHECK(engine->travelState() == State::Idle);
    CHECK(assets.liveCount() == live);
    CHECK(reg.valid(chest));

    REQUIRE(engine->prepareTravel("tiled/warp_b.tmj", "from_a"));
    finishPreparation(*engine);
    REQUIRE(engine->travelState() == State::Ready);
    REQUIRE(engine->step(3));
    CHECK(reg.valid(chest));
    REQUIRE(engine->queuePreparedTravel());
    CHECK_FALSE(engine->queuePreparedTravel());
    REQUIRE(engine->step(0));
    CHECK(engine->travelState() == State::Queued);
    CHECK(scene.physics().bodyCount() == bodies);
    engine->cancelPreparedTravel();
    REQUIRE(engine->step(1));
    CHECK(reg.valid(chest));

    REQUIRE(engine->prepareTravel("tiled/warp_b.tmj", "from_a"));
    finishPreparation(*engine);
    REQUIRE(engine->queuePreparedTravel());
    REQUIRE(engine->step(1));
    CHECK(engine->travelState() == State::Idle);
    CHECK(engine->tiledMap()->path == "tiled/warp_b.tmj");
    CHECK_FALSE(reg.valid(chest));
    CHECK(scene.physics().bodyCount() + 1 == bodies);
    CHECK(positionOf(*engine, hero) == *engine->spawnPoint("from_a"));

    REQUIRE(engine->prepareTravel("tiled/warp_a.tmj", "start"));
    finishPreparation(*engine);
    REQUIRE(engine->queuePreparedTravel());
    engine->transition({});
    CHECK(engine->travelState() == State::Idle);
    CHECK_FALSE(engine->prepareTravel("tiled/warp_a.tmj", "start"));
    settle(*engine);
    CHECK(engine->tiledMap()->path == "tiled/warp_b.tmj");
    REQUIRE(engine->prepareTravel("tiled/warp_a.tmj", "start"));
    REQUIRE(engine->loadMap("tiled/warp_b.tmj", {.prefabFolder = "tiled/prefabs"}));
    CHECK(engine->travelState() == State::Idle);
    REQUIRE(engine->prepareTravel("tiled/warp_a.tmj", "start"));
    engine->setScene(std::make_unique<scene::Scene>());
    CHECK(engine->travelState() == State::Idle);
}

TEST_CASE("Prepared travel: dependency failures preserve the old world and shared sprite") {
    using namespace obskur;
    using State = Engine::TravelState;
    namespace fs = std::filesystem;
    using Json = nlohmann::json;
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "travel-stage";
    fs::remove_all(root);
    fs::create_directories(root / "tiled/prefabs");
    const auto base = Json::parse(std::ifstream(kFixtures / "tiled/warp_a.tmj"));
    auto writeMap = [&](const char* path, const char* type, bool missingOverride = false) {
        auto tiled = base;
        auto& object = tiled["layers"].back()["objects"][2];
        object["class"] = type;
        if (missingOverride)
            object["properties"] = Json::array(
                {{{"name", "Sprite.image"}, {"type", "file"}, {"value", "absent.png"}}});
        std::ofstream(root / "tiled" / path) << tiled;
    };
    writeMap("actor.tmj", "Hero");
    writeMap("sound.tmj", "Sound");
    std::ofstream(root / "tiled/prefabs/Sound.json")
        << R"({"components":{"AudioSource":{"sound":"../../combat/bow.wav"}}})";
    auto missingTile = base;
    missingTile["tilesets"][0]["source"] = "gone.tsj";
    std::ofstream(root / "tiled/invalid.tmj") << missingTile;
    writeMap("stage.tmj", "Crate");
    writeMap("bad.tmj", "Missing");
    writeMap("override.tmj", "Crate", true);
    const auto file = root / "tiled/prefabs/Crate.json";
    std::ofstream(file) << R"({"components":{"Sprite":{"image":"../absent.png"}}})";
    auto engine = test::makeRenderEngine(glm::vec4{0, 0, 0, 1});
    auto& assets = engine->assets();
    REQUIRE(assets.vfs().mount(fs::path(OBSKUR_SOURCE_DIR) / "assets"));
    REQUIRE(assets.vfs().mount(kFixtures));
    REQUIRE(assets.vfs().mount(root));
    REQUIRE(engine->loadMap("tiled/warp_a.tmj", {.prefabFolder = "tiled/prefabs"}));
    const auto chest = findNamed(*engine, "chest");
    auto& reg = engine->scene().registry();
    REQUIRE(reg.valid(chest));
    REQUIRE(engine->step(1));
    const auto live = assets.liveCount();
    auto unchanged = [&] {
        CHECK(engine->travelState() == State::Failed);
        CHECK_FALSE(engine->queuePreparedTravel());
        REQUIRE(engine->step(1));
        CHECK(engine->tiledMap()->path == "tiled/warp_a.tmj");
        CHECK(reg.valid(chest));
        CHECK(assets.liveCount() == live);
    };
    // A sheet and a sound use different upload paths. Cancellation must drop both.
    for (const auto* path : {"tiled/actor.tmj", "tiled/sound.tmj"}) {
        REQUIRE(engine->prepareTravel(path, ""));
        finishPreparation(*engine);
        REQUIRE(engine->travelState() == State::Ready);
        CHECK(assets.liveCount() == live + 3);
        engine->cancelPreparedTravel();
        CHECK(assets.liveCount() == live);
    }
    for (const auto* path : {"tiled/missing.tmj", "tiled/invalid.tmj", "tiled/bad.tmj",
                             "tiled/stage.tmj", "tiled/warp_b.tmj"}) {
        CAPTURE(path);
        REQUIRE(engine->prepareTravel(path, "start"));
        finishPreparation(*engine);
        unchanged();
    }
    std::ofstream(file) << R"({"components":{"Sprite":{"image":"../tops.png"}}})";
    REQUIRE(engine->prepareTravel("tiled/override.tmj", "start"));
    finishPreparation(*engine);
    unchanged();
    // Valid pixels, but no atlas region. Check both the initial upload and replacement
    // after queueing. The manager must release the rejected image when we drop our pin.
    for (bool afterQueue : {false, true}) {
        if (afterQueue) {
            REQUIRE(engine->prepareTravel("tiled/stage.tmj", "start"));
            finishPreparation(*engine);
            REQUIRE(engine->queuePreparedTravel());
        }
        auto oversized =
            assets.add("tiled/tops.png", assets::Image(engine->atlas().pageSize() + 1, 1));
        if (afterQueue) {
            REQUIRE(engine->step(1));
        } else {
            REQUIRE(engine->prepareTravel("tiled/stage.tmj", "start"));
            finishPreparation(*engine);
        }
        oversized.reset();
        unchanged();
    }
    for (bool changeMap : {false, true}) {
        REQUIRE(engine->prepareTravel("tiled/stage.tmj", "start"));
        finishPreparation(*engine);
        REQUIRE(engine->queuePreparedTravel());
        const auto id = changeMap ? assets.load<world::TiledMap>("tiled/stage.tmj").id()
                                  : assets.load<scene::Prefab>("tiled/prefabs/Crate.json").id();
        REQUIRE(assets.reload(id));
        assets.waitAll();
        unchanged();
    }
    REQUIRE(engine->prepareTravel("tiled/stage.tmj", "start"));
    finishPreparation(*engine);
    REQUIRE(engine->queuePreparedTravel());
    REQUIRE(fs::remove(file));
    REQUIRE(engine->step(1));
    unchanged();
    std::ofstream(file) << R"({"components":{"Sprite":{"image":"../tops.png"}}})";
    REQUIRE(engine->prepareTravel("tiled/stage.tmj", "start"));
    finishPreparation(*engine);
    REQUIRE(engine->queuePreparedTravel());
    REQUIRE(engine->step(1));
    CHECK_FALSE(reg.valid(chest));
    const auto crate = findNamed(*engine, "chest");
    REQUIRE(reg.all_of<scene::Sprite>(crate));
    const auto image = reg.get<scene::Sprite>(crate).image;
    REQUIRE(image < engine->spriteImages().size());
    const auto refs = assets.refCount(image);
    REQUIRE(refs > 0);
    REQUIRE(engine->prepareTravel("tiled/stage.tmj", "from_b"));
    finishPreparation(*engine);
    CHECK(assets.refCount(image) > refs);
    engine->cancelPreparedTravel();
    CHECK(assets.refCount(image) == refs);
    CHECK(engine->spriteImages()[image].size.x > 0);
    REQUIRE(engine->travel("tiled/warp_b.tmj", "from_a", std::nullopt));
    CHECK(assets.refCount(image) == 0);
    REQUIRE(engine->step(1));
    CHECK_FALSE(reg.valid(crate));
    CHECK(engine->spriteImages()[image].size.x == 0);
    // The cellar soundtrack can reuse the released numeric slot in this step.
    for (auto id : assets.liveIds()) CHECK(assets.path(id) != "tiled/tops.png");
    fs::remove_all(root);
}

TEST_CASE("campaign profiles recover older saves and discard interrupted destinations") {
    using namespace obskur;
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "campaign";
    fs::remove_all(root);
    fs::create_directories(root);
    auto engine = test::makeRenderEngine({.prefPath = root.string()});
    REQUIRE(engine->assets().vfs().mount(kFixtures));
    REQUIRE(engine->loadMap("tiled/warp_a.tmj", {.prefabFolder = "tiled/prefabs"}));
    const auto file = root / "slot1.json";
    fs::copy_file(kFixtures / "saves/v2.json", file);
    const auto old = readLocalText(file);
    REQUIRE(engine->loadSlot("slot1"));
    CHECK(engine->world().integer("reward.gold") == 12);
    CHECK(engine->world().flag("reward.claimed"));
    CHECK(readLocalText(file) == old);
    REQUIRE(engine->setSaveProfile("lys"));
    CHECK_FALSE(engine->setSaveProfile("../other"));
    CHECK(engine->saveProfile() == "lys");
    CHECK_FALSE(engine->loadSlot("slot1"));
    for (int i = 1; i <= 3; ++i) {
        engine->world().add("journey");
        REQUIRE(engine->saveSlot("slot1"));
    }
    const auto primary = root / "profile-lys-slot1.json";
    std::ofstream(primary) << "{";
    std::ofstream(primary.string() + ".bak1") << "[]";
    CHECK_NOTHROW(engine->saveScreen(true));
    engine->uiStack().pop();
    REQUIRE(engine->loadSlot("slot1"));
    CHECK(engine->world().integer("journey") == 1);
    CHECK(readLocalText(primary) == "{");
#if OBSKUR_EDITOR
    REQUIRE(engine->saveSlot("quick"));
#endif
    REQUIRE(engine->setSaveProfile("ash"));
    CHECK_FALSE(engine->loadSlot("quick"));
    CHECK_FALSE(engine->loadSlot("slot1"));
    engine->world().add("journey");
    REQUIRE(engine->saveSlot("slot1"));
    REQUIRE(engine->setSaveProfile("lys"));
    REQUIRE(engine->travel("tiled/warp_b.tmj", "from_a"));
    CHECK_FALSE(engine->saveSlot("slot2"));
    CHECK_FALSE(engine->loadSlot("slot2"));
    CHECK(engine->transitioning());
    REQUIRE(engine->loadSlot("slot1"));
    CHECK_FALSE(engine->transitioning());
    REQUIRE(engine->step(80));
    CHECK(engine->tiledMap()->path == "tiled/warp_a.tmj");
    REQUIRE(engine->prepareTravel("tiled/warp_b.tmj", "from_a"));
    finishPreparation(*engine);
    REQUIRE(engine->queuePreparedTravel());
    CHECK_FALSE(engine->saveSlot("slot2"));
    REQUIRE(engine->loadSlot("slot1"));
    CHECK(engine->travelState() == Engine::TravelState::Idle);
    REQUIRE(engine->step(2));
    CHECK(engine->tiledMap()->path == "tiled/warp_a.tmj");
    REQUIRE(engine->setSaveProfile("ash"));
    REQUIRE(engine->loadSlot("slot1"));
    CHECK(engine->world().integer("journey") == 2);
    REQUIRE(engine->setSaveProfile(""));
    REQUIRE(engine->loadSlot("slot1"));
    CHECK(engine->world().integer("journey") == 0);
    const auto before = engine->world().toJson();
    std::ofstream(file) << R"({"version":777,"map":"future.tmj"})";
    const auto future = readLocalText(file);
    CHECK_FALSE(engine->loadSlot("slot1"));
    CHECK_FALSE(engine->saveSlot("slot1"));
    CHECK(engine->world().toJson() == before);
    CHECK(readLocalText(file) == future);
    fs::remove_all(root);
}
