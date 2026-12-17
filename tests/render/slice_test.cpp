#include "app/game_project.hpp"
#include "render_fixture.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/items/items.hpp"
#include "script/script_host.hpp"
#include "sim/scene/state_hash.hpp"
#include "support/golden.hpp"
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
namespace {
using namespace obskur;
std::unique_ptr<Engine> sample(const std::filesystem::path& prefs,
                               std::filesystem::path project = {}) {
    auto e = test::makeRenderEngine(
        {.window = {480, 270}, .resolution = {240, 135}, .prefPath = prefs.string()});
    auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    REQUIRE(e->assets().vfs().mount(src / "assets"));
    REQUIRE(e->assets().vfs().mount(project.empty() ? src / "games/sample" : project));
    auto manifest = parseManifest(*e->assets().vfs().readText("game.json"));
    REQUIRE(manifest);
    REQUIRE(startProject(*e, *manifest));
    return e;
}
TEST_CASE("the hollow bell from title through death and continue to credits") {
    auto root = std::filesystem::temp_directory_path() / "obskur_render_tests" / "slice";
    std::filesystem::remove_all(root);
    auto e = sample(root);
    int steps = 0;
    auto step = [&](int n) {
        REQUIRE(e->step(n));
        steps += n;
    };
    auto press = [&](SDL_Scancode code, int n = 1) {
        e->inputDevices().keyDown(static_cast<std::uint16_t>(code));
        step(n);
        e->inputDevices().keyUp(static_cast<std::uint16_t>(code));
        step(1);
    };
    auto talk = [&] {
        press(SDL_SCANCODE_E);
        for (int i = 0; i < 8 && e->dialogue().active(); ++i) press(SDL_SCANCODE_RETURN);
    };
    step(2);
    press(SDL_SCANCODE_RETURN);
    press(SDL_SCANCODE_BACKSPACE);
    talk();
    CHECK(e->quests().state("crypt") == rpg::QuestState::Active);
    press(SDL_SCANCODE_D, 33);
    step(60);
    REQUIRE(e->tiledMap()->path == "maps/crypt.tmj");
    press(SDL_SCANCODE_D, 44);
    step(400);
    REQUIRE(e->uiStack().top());
    REQUIRE(e->uiStack().top()->name() == "game_over");
    press(SDL_SCANCODE_RETURN);
    step(4);
    press(SDL_SCANCODE_E);
    step(3);
    press(SDL_SCANCODE_D, 22);
    press(SDL_SCANCODE_E);
    step(4);
    press(SDL_SCANCODE_D, 20);
    for (int i = 0; i < 3; i++) press(SDL_SCANCODE_J);
    press(SDL_SCANCODE_D, 22);
    step(65);
    for (int i = 0; i < 5; i++) press(SDL_SCANCODE_J);
    press(SDL_SCANCODE_A, 78);
    step(70);
    talk();
    step(5);
    CHECK(e->world().flag("crypt.done"));
    REQUIRE(e->uiStack().top());
    CHECK(e->uiStack().top()->name() == "credits");
#if OBSKUR_EDITOR
    REQUIRE(e->writeReport(root / "report"));
    e.reset();
    auto replay = sample(root / "replay");
    REQUIRE(replay->replayCapture(root / "report/replay.json"));
    REQUIRE(replay->step(steps));
    CHECK_FALSE(replay->replayFailed());
    CHECK(replay->world().flag("crypt.done"));
#endif
}
TEST_CASE("cutscene navigation stops at the authored point on play and skip") {
    for (bool skip : {false, true}) {
        auto e =
            sample(std::filesystem::temp_directory_path() / "obskur_render_tests" / "nav_scene");
        e->uiStack().pop();
        REQUIRE(e->step(2));
        std::string why;
        REQUIRE_MESSAGE(e->scripts()->startChunk(R"(
            cutscene.play(function()
                local oda=find("oda")
                assert(cutscene.move(oda,48,142,40))
                assert(cutscene.face(oda,"west"))
                cutscene.say(oda,"Closed for the night.",0.2)
                world.set_flag("at.inn",true)
            end)
        )",
                                                 "walk", &why),
                        why);
        REQUIRE(e->step(2));
        REQUIRE(e->cutscene().active());
        if (skip) e->cutscene().skip();
        REQUIRE(e->step(skip ? 3 : 150));
        CHECK_FALSE(e->cutscene().active());
        CHECK(e->world().flag("at.inn"));
        bool found = false;
        for (auto [actor, n, t] : e->scene().registry().view<rpg::Npc, scene::Transform>().each()) {
            if (n.def != "oda") continue;
            found = true;
            CHECK(t.x == doctest::Approx(48));
            CHECK(t.y == doctest::Approx(142));
        }
        CHECK(found);
    }
}
void golden(Engine& e, const char* name) {
    REQUIRE(e.step(2));
    auto check = test::checkGolden(name, e.lastUi(), 0, test::defaultGoldenConfig());
    CHECK_MESSAGE(check.passed, check.message);
}
TEST_CASE("sample slots survive failed writes, continue consistently and migrate v1") {
    auto root = std::filesystem::temp_directory_path() / "obskur_render_tests" / "slots";
    std::filesystem::remove_all(root);
    auto e = sample(root);
    e->uiStack().pop();
    REQUIRE(e->step(5));
    REQUIRE(e->saveSlot("slot1"));
    REQUIRE(std::filesystem::exists(root / "slot1.png"));
    REQUIRE(e->step(20));
    auto expected = e->world().toJson();
    std::filesystem::create_directory(root / "slot1.json.tmp");
    e->world().setFlag("unsaved", true);
    CHECK_FALSE(e->saveSlot("slot1"));
    REQUIRE(e->loadSlot("slot1"));
    REQUIRE(e->step(20));
    CHECK(e->world().toJson() == expected);
    e->saveScreen(true);
    golden(*e, "save_slots");
    e->uiStack().pop();
    std::filesystem::copy_file(std::filesystem::path(OBSKUR_SOURCE_DIR) /
                                   "tests/fixtures/saves/v1.json",
                               root / "slot2.json");
    REQUIRE(e->loadSlot("slot2"));
    REQUIRE_FALSE(e->players().empty());
    CHECK(e->tiledMap()->path == "maps/town.tmj");
    CHECK(e->scene().registry().get<rpg::Inventory>(e->players().front()).count("key") == 1);
}
#if OBSKUR_EDITOR
TEST_CASE("committed Hollow Bell capture replays through credits") {
    auto root =
        std::filesystem::temp_directory_path() / "obskur_render_tests" / "committed_playtest";
    std::filesystem::remove_all(root);
    auto e = sample(root);
    auto path =
        std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/playtest/hollow_bell.json";
    REQUIRE(e->replayCapture(path));
    auto steps = nlohmann::json::parse(std::ifstream(path)).at("input").at("steps").get<int>();
    REQUIRE(e->step(steps));
    CHECK_FALSE(e->replayFailed());
    CHECK(e->world().flag("crypt.done"));
}
TEST_CASE("sample live commands, evening schedule, shop, checkpoint and boss route") {
    auto root = std::filesystem::temp_directory_path() / "obskur_render_tests" / "commands";
    std::filesystem::remove_all(root);
    auto e = sample(root);
    e->uiStack().pop();
    REQUIRE(e->step(3));
    auto cmd = [&](const char* command) { REQUIRE_MESSAGE(e->runConsoleLine(command), command); };
    auto& reg = e->scene().registry();
    entt::entity oda = entt::null;
    for (auto [actor, n] : reg.view<rpg::Npc>().each())
        if (n.def == "oda") oda = actor;
    REQUIRE(reg.valid(oda));
    cmd("/time 12");
    REQUIRE(e->step(90));
    auto at = [&](int x, int y) {
        auto t = reg.get<scene::Transform>(oda);
        CAPTURE(t.x);
        CAPTURE(t.y);
        CHECK(glm::length(glm::vec2{t.x - float(x), t.y - float(y)}) < 4.f);
    };
    at(60, 127);
    cmd("/time 18");
    REQUIRE(e->step(120));
    at(48, 142);
    cmd("/talk oda");
    golden(*e, "shop");
    e->uiStack().pop();
    REQUIRE(e->saveSlot("quick"));
    auto hash = scene::stateHash(e->scene());
    cmd("/teleport 32 64");
    REQUIRE(e->step(5));
    REQUIRE(e->loadSlot("quick"));
    CHECK(scene::stateHash(e->scene()) == hash);
    cmd("/god on");
    cmd("/level 5");
    cmd("/give key 1");
    cmd("/stage crypt report");
    CHECK(e->quests().stage("crypt") == "report");
    // Talking during report turns in the quest and pauses the game on credits.
    cmd("/stage crypt search");
    cmd("/talk mira mira");
    REQUIRE(e->dialogue().active());
    e->dialogue().end();
    cmd("/warp maps/crypt.tmj start");
    REQUIRE(e->step(60));
    REQUIRE(e->tiledMap()->path == "maps/crypt.tmj");
    cmd("/teleport 106 54");
    REQUIRE_FALSE(reg.view<rpg::Enemy>().empty());
    cmd("/killall");
    REQUIRE(e->step(2));
    CHECK(reg.view<rpg::Enemy>().empty());
}
TEST_CASE("designer adds a quest, NPC, Ink, item and warp to a running sample") {
    namespace fs = std::filesystem;
    auto root = fs::temp_directory_path() / "obskur_render_tests" / "designer";
    fs::remove_all(root);
    fs::create_directories(root);
    auto src = fs::path(OBSKUR_SOURCE_DIR);
    auto dir = root / "game";
    fs::copy(src / "games/sample", dir, fs::copy_options::recursive);
    auto e = sample(root / "prefs", dir);
    e->uiStack().pop();
    REQUIRE(e->step(2));
    std::ofstream(dir / "data/npcs/extra.json")
        << R"({"courier":{"name":"Courier","story":"return.ink.json","knot":"courier"}})";
    std::ofstream(dir / "data/items/extra.json") << R"({"seal":{"category":"key"}})";
    std::ofstream(dir / "data/quests/extra.json")
        << R"({"delivery":{"name":"A delivery","stages":"deliver","rewards":"seal 1"}})";
    std::ofstream(dir / "data/quest_stages/extra.json")
        << R"({"delivery.deliver":{"objectives":"collect key"}})";
    fs::copy_file(src / "tests/fixtures/designer/return.ink.json", dir / "return.ink.json");
    auto town = dir / "maps/town.tmj";
    auto map = nlohmann::json::parse(std::ifstream(town));
    auto& objects = map["layers"].back()["objects"];
    auto npc = objects[1], warp = objects.back();
    npc["name"] = "courier";
    npc["id"] = 8;
    npc["x"] = 52;
    npc["properties"] =
        nlohmann::json::parse(R"([{"name":"Npc.def","type":"string","value":"courier"}])");
    warp["id"] = 9;
    warp["name"] = "shortcut";
    warp["x"] = 32;
    warp["y"] = 80;
    objects.push_back(npc);
    objects.push_back(warp);
    std::ofstream(town) << map.dump();
    fs::last_write_time(town, fs::last_write_time(town) + std::chrono::seconds(5));
    REQUIRE(e->pollHotReload() >= 5);
    e->assets().waitAll();
    REQUIRE(e->step(2));
    REQUIRE(e->mapInstance().warps.size() == 2);
    REQUIRE(e->runConsoleLine("/talk courier courier"));
    auto press = [&](SDL_Scancode code) {
        e->inputDevices().keyDown(static_cast<std::uint16_t>(code));
        REQUIRE(e->step(1));
        e->inputDevices().keyUp(static_cast<std::uint16_t>(code));
        REQUIRE(e->step(1));
    };
    for (int i = 0; i < 6 && e->dialogue().active(); i++) press(SDL_SCANCODE_RETURN);
    REQUIRE(e->quests().state("delivery") == rpg::QuestState::Active);
    REQUIRE(e->runConsoleLine("/teleport 32 80"));
    REQUIRE(e->step(65));
    REQUIRE(e->tiledMap()->path == "maps/crypt.tmj");
    press(SDL_SCANCODE_E);
    REQUIRE(e->step(5));
    CHECK(e->scene().registry().get<rpg::Inventory>(e->players().front()).has("seal"));
}
#endif
} // namespace
