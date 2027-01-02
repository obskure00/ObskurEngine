#include "app/checkpoint.hpp"
#include "app/game_project.hpp"
#include "core/local_file.hpp"
#include "render_fixture.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/combat/damage.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/items/equipment.hpp"
#include "rpg/items/items.hpp"
#include "rpg/save/campaign.hpp"
#include "rpg/stats/stats.hpp"
#include "rpg/stats/status.hpp"
#include "script/script_host.hpp"
#include "sim/anim/composition.hpp"
#include "sim/scene/state_hash.hpp"
#include "support/golden.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <nlohmann/json.hpp>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
namespace {
using namespace obskur;
std::unique_ptr<Engine> sample(const std::filesystem::path& prefs,
                               std::filesystem::path project = {}, bool legacy = false) {
    auto e = test::makeRenderEngine(
        {.window = {480, 270}, .resolution = {240, 135}, .prefPath = prefs.string()});
    auto src = std::filesystem::path(OBSKUR_SOURCE_DIR);
    REQUIRE(e->assets().vfs().mount(src / "assets"));
    REQUIRE(e->assets().vfs().mount(project.empty() ? src / "games/sample" : project));
    auto manifest = parseManifest(*e->assets().vfs().readText("game.json"));
    REQUIRE(manifest);
    if (legacy) manifest->systems = {};
    REQUIRE(startProject(*e, *manifest));
    return e;
}
struct BellLog {
    std::vector<rpg::Damaged> hits;
    std::vector<rpg::EnemyDefeated> defeats;
    std::vector<rpg::BossPhase> phases;
    std::vector<rpg::AbilityUsed> casts;
    void hit(const rpg::Damaged& d) { hits.push_back(d); }
    void defeat(const rpg::EnemyDefeated& d) { defeats.push_back(d); }
    void phase(const rpg::BossPhase& d) { phases.push_back(d); }
    void cast(const rpg::AbilityUsed& d) { casts.push_back(d); }
};
TEST_CASE("the hollow bell from title through death and continue to credits") {
    auto root = std::filesystem::temp_directory_path() / "obskur_render_tests" / "slice";
    bool heavy = false;
    bool gamepad = false;
    SUBCASE("strike with keyboard") {}
    SUBCASE("strike with gamepad and accessibility preferences") {
        gamepad = true;
        root += "_gamepad";
    }
    SUBCASE("cleave") {
        heavy = true;
        root += "_cleave";
    }
    std::filesystem::remove_all(root);
    BellLog log;
    auto e = sample(root);
    if (gamepad) {
        const auto before = e->saveData();
        REQUIRE(e->setLocale("de"));
        auto settings = e->settings();
        settings.highContrast = settings.subtitles = settings.numberedSlots =
            settings.reducedMotion = true;
        e->setSettings(settings);
        CHECK(e->saveData() == before);
    }
    auto& events = e->scene().events();
    events.sink<rpg::Damaged>().connect<&BellLog::hit>(log);
    events.sink<rpg::EnemyDefeated>().connect<&BellLog::defeat>(log);
    events.sink<rpg::BossPhase>().connect<&BellLog::phase>(log);
    events.sink<rpg::AbilityUsed>().connect<&BellLog::cast>(log);
    int steps = 0;
    auto step = [&](int n) {
        REQUIRE(e->step(n));
        steps += n;
    };
    auto press = [&](SDL_Scancode code, int n = 1) {
        auto& devices = e->inputDevices();
        if (gamepad) {
            // Drive the same route through SDL buttons alone. No keyboard
            // fallback if the walkthrough later adds an unmapped step.
            SDL_GamepadButton button = SDL_GAMEPAD_BUTTON_INVALID;
            switch (code) {
            case SDL_SCANCODE_E:
                button = SDL_GAMEPAD_BUTTON_WEST;
                break;
            case SDL_SCANCODE_RETURN:
                button = SDL_GAMEPAD_BUTTON_SOUTH;
                break;
            case SDL_SCANCODE_BACKSPACE:
            case SDL_SCANCODE_J:
                button = SDL_GAMEPAD_BUTTON_EAST;
                break;
            case SDL_SCANCODE_D:
                button = SDL_GAMEPAD_BUTTON_DPAD_RIGHT;
                break;
            case SDL_SCANCODE_A:
                button = SDL_GAMEPAD_BUTTON_DPAD_LEFT;
                break;
            default:
                break;
            }
            REQUIRE(button != SDL_GAMEPAD_BUTTON_INVALID);
            devices.gamepadButton(static_cast<std::uint16_t>(button), true);
            step(n);
            devices.gamepadButton(static_cast<std::uint16_t>(button), false);
        } else {
            devices.keyDown(static_cast<std::uint16_t>(code));
            step(n);
            devices.keyUp(static_cast<std::uint16_t>(code));
        }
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
    step(332);
    REQUIRE(e->uiStack().top());
    REQUIRE(e->uiStack().top()->name() == "game_over");
    REQUIRE(log.hits.size() == 6);
    for (auto& d : log.hits) CHECK(d.amount == 5);
    CHECK(log.defeats.empty());
    log = {};
    press(SDL_SCANCODE_RETURN);
    step(4);
    REQUIRE(e->players().size() == 1);
    auto player = e->players().front();
    const auto hp = [&] {
        return e->scene().registry().get<rpg::Stats>(player).block.current("hp");
    };
    CHECK(hp() == 30);
    CHECK(e->strings().locale() == (gamepad ? "de" : "en"));
    CHECK(e->settings().highContrast == gamepad);
    CHECK(e->settings().numberedSlots == gamepad);
    CHECK(e->settings().subtitles == gamepad);
    CHECK(e->settings().reducedMotion == gamepad);
    CHECK(e->quests().stage("crypt") == "search");
    CHECK_FALSE(e->world().flag("crypt.lever"));
    press(SDL_SCANCODE_E);
    step(3);
    press(SDL_SCANCODE_D, 22);
    press(SDL_SCANCODE_E);
    step(4);
    press(SDL_SCANCODE_D, 20);
    auto fight = [&](int strikes) {
        for (int i = 0; i < (heavy ? strikes / 2 : strikes); ++i) {
            press(heavy ? SDL_SCANCODE_R : SDL_SCANCODE_J);
            step(heavy ? 30 : 12);
        }
    };
    fight(2);
    REQUIRE(log.defeats.size() == 2);
    CHECK(e->world().integer("crypt.slimes") == 2);
    CHECK(e->quests().stage("crypt") == "search");
    CHECK_FALSE(e->world().flag("guardian.awake"));
    const double before = hp();
    press(SDL_SCANCODE_D, 22);
    step(65);
    CHECK(e->world().flag("guardian.awake"));
    CHECK(hp() == before);
    fight(4);
    REQUIRE(log.phases.size() == 1);
    CHECK(log.phases.front().brain == "rage");
    REQUIRE(log.defeats.size() == 3);
    CHECK(log.defeats[0].enemy == "slime");
    CHECK(log.defeats[1].enemy == "slime");
    CHECK(log.defeats[2].enemy == "guardian");
    CHECK(log.phases.front().entity == log.defeats[2].entity);
    for (const auto& defeated : log.defeats) {
        CHECK(defeated.killer == player);
        int total = 0;
        for (const auto& hit : log.hits) {
            if (hit.target != defeated.entity) continue;
            CHECK(hit.attacker == player);
            CHECK(hit.amount == (heavy ? 12 : 6));
            total += hit.amount;
        }
        CHECK(total == (defeated.enemy == "guardian" ? 24 : 12));
    }
    int dealt = 0;
    for (const auto& hit : log.hits)
        if (hit.target == player) {
            CHECK(hit.amount == 5);
            dealt += hit.amount;
        }
    CHECK(hp() == 30 - dealt);
    int used = 0;
    for (const auto& cast : log.casts)
        if (cast.entity == player) {
            CHECK(cast.ability == (heavy ? "cleave" : "strike"));
            ++used;
        }
    CHECK(used == (heavy ? 3 : 6));
    CHECK(std::ranges::any_of(log.casts, [&](const auto& cast) {
        return cast.entity == log.defeats.back().entity && cast.ability == "fury";
    }));
    CHECK(e->quests().stage("crypt") == "report");
    CHECK(e->scene().registry().get<rpg::Inventory>(player).count("bell") == 0);
    press(SDL_SCANCODE_A, 78);
    step(70);
    talk();
    step(5);
    CHECK(e->world().flag("crypt.done"));
    CHECK(e->quests().state("crypt") == rpg::QuestState::Completed);
    REQUIRE(e->players().size() == 1);
    CHECK(e->scene().registry().get<rpg::Inventory>(e->players().front()).count("bell") == 1);
    REQUIRE(e->uiStack().top());
    CHECK(e->uiStack().top()->name() == "credits");
#if OBSKUR_EDITOR
    REQUIRE(e->writeReport(root / "report"));
    e.reset();
    auto replay = sample(root / "replay");
    auto report = nlohmann::json::parse(std::ifstream(root / "report/replay.json"));
    REQUIRE(report.at("saveVersion") == 3);
    for (const auto& version : nlohmann::json::array({1, 4, 4294967299ULL, "3", 3.0})) {
        report["saveVersion"] = version;
        std::ofstream(root / "report/invalid.json") << report;
        CHECK_FALSE(replay->replayCapture(root / "report/invalid.json"));
    }
    REQUIRE(replay->replayCapture(root / "report/replay.json"));
    REQUIRE(replay->step(steps));
    CHECK_FALSE(replay->replayFailed());
    CHECK(replay->world().flag("crypt.done"));
    REQUIRE(replay->uiStack().top());
    CHECK(replay->uiStack().top()->name() == "credits");
    REQUIRE(replay->players().size() == 1);
    CHECK(replay->scene().registry().get<rpg::Inventory>(replay->players().front()).count("bell") ==
          1);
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
TEST_CASE("sample timeline runs from Lua, walks Oda and holds the reward until Mira is answered") {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "town-timeline";
    fs::remove_all(root);
    fs::create_directories(root);
    std::ofstream(root / "timeline-walk.json") << R"({"version":1,"cues":[
       {"track":"move","actor":"oda","x":48,"y":142,"speed":40,"at":0,"duration":90},
       {"track":"reward","at":90,"duration":0,"value":"walk.reward","grant":"walk"}
    ]})";
    auto e = sample(root / "prefs");
    REQUIRE(e->assets().vfs().mount(root));
    e->uiStack().pop();
    REQUIRE(e->step(2));
    std::string why;
    for (bool skip : {false, true}) {
        REQUIRE_MESSAGE(e->scripts()->startChunk(R"(
            assert(cutscene.timeline("walk"))
            world.add("walk.returns",1)
        )",
                                                 "walk", &why),
                        why);
        REQUIRE(e->cutscene().active());
        if (skip) e->cutscene().skip();
        REQUIRE(e->step(skip ? 2 : 93));
        CHECK_FALSE(e->cutscene().active());
        CHECK(e->world().integer("walk.reward") == 1);
        CHECK(e->world().integer("walk.returns") == (skip ? 2 : 1));
        bool found = false;
        for (auto [actor, n, t] : e->scene().registry().view<rpg::Npc, scene::Transform>().each()) {
            if (n.def != "oda") continue;
            found = true;
            CHECK(t.x == doctest::Approx(48));
            CHECK(t.y == doctest::Approx(142));
        }
        CHECK(found);
    }
    const auto saved = e->saveData();
    e->world().erase("timeline.walk.grant.walk");
    REQUIRE(e->restoreData(saved));
    REQUIRE(e->world().flag("timeline.walk.grant.walk"));
    REQUIRE(e->cutscene().playTimeline("walk"));
    e->cutscene().skip();
    REQUIRE(e->step(2));
    CHECK(e->world().integer("walk.reward") == 1);
    std::ofstream(root / "timeline-error.json") << R"({"version":1,"cues":[
       {"track":"reward","at":1,"duration":0,"value":"walk.invalid","grant":"broken"}
    ]})";
    e->world().setFlag("walk.invalid", true);
    REQUIRE(e->scripts()->startChunk(R"(
        world.set_flag("walk.detected", not cutscene.timeline("error"))
    )",
                                     "bad timeline", &why));
    REQUIRE(e->step(4));
    CHECK(e->world().flag("walk.detected"));
    CHECK_FALSE(e->world().flag("timeline.error.grant.broken"));
    REQUIRE_MESSAGE(e->cutscene().playTimeline("welcome"), e->cutscene().timelineError());
    REQUIRE(e->step(75));
    CHECK(e->scriptLine() == "That bell again. Do you hear it?");
    e->cutscene().skip();
    REQUIRE(e->step(5));
    REQUIRE(e->dialogue().view().choices.size() == 2);
    CHECK(e->world().integer("town.welcome") == 0);
    e->inputDevices().keyDown(SDL_SCANCODE_RETURN);
    REQUIRE(e->step(1));
    e->inputDevices().keyUp(SDL_SCANCODE_RETURN);
    REQUIRE(e->step(5));
    CHECK_FALSE(e->cutscene().active());
    CHECK(e->world().integer("town.welcome") == 1);
    CHECK(e->world().text("quest.crypt.state") == "active");
}
void golden(Engine& e, const char* name) {
    REQUIRE(e.step(2));
    auto check = test::checkGolden(name, e.lastUi(), 0, test::defaultGoldenConfig());
    CHECK_MESSAGE(check.passed, check.message);
}
TEST_CASE("outfit: loading rebuilds the same equipment preview and stats from item records") {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "outfit_save";
    const auto src = fs::path(OBSKUR_SOURCE_DIR);
    const auto project = root / "project";
    fs::remove_all(root);
    fs::create_directories(root);
    fs::copy(src / "games/sample", project, fs::copy_options::recursive);
    fs::copy(src / "tests/fixtures/aseprite", project / "dress", fs::copy_options::recursive);
    std::ofstream(project / "data/items/gear.json") << R"({
        "outfit_sword":{"slot":"weapon","category":"equipment","layer":"dress/hero_sword.json","modifiers":"attack +4"},
        "outfit_armour":{"slot":"body","category":"equipment","layer":"dress/hero_armour.json","swap":1}
    })";
    auto e = sample(root / "prefs", project);
    e->uiStack().pop();
    REQUIRE(e->step(3));
    auto& reg = e->scene().registry();
    REQUIRE_FALSE(e->players().empty());
    const auto hero = e->players().front();
    auto& stats = reg.get<rpg::Stats>(hero).block;
    const auto base = stats.get("attack");
    auto book = rpg::ItemLibrary::fromRecords(e->records(), stats.sheet());
    REQUIRE(book);
    auto& gear = reg.get_or_emplace<rpg::Equipment>(hero);
    auto& layers = reg.get_or_emplace<scene::SpriteLayers>(hero);
    for (auto id : {"outfit_sword", "outfit_armour"})
        REQUIRE(rpg::equip(*book, gear, id, nullptr, &stats, &layers) ==
                rpg::EquipResult::Equipped);

    const auto sheet = e->assets().loadNow<anim::SpriteSheet>("dress/hero.json");
    REQUIRE(sheet.ready());
    auto preview = [&]() {
        REQUIRE(e->step(1));
        e->assets().waitAll();
        REQUIRE(e->step(1));
        REQUIRE_FALSE(e->players().empty());
        auto actor = e->players().front();
        auto& current = e->scene().registry();
        CHECK(current.get<rpg::Stats>(actor).block.get("attack") == doctest::Approx(base + 4));
        const auto& outfit = current.get<scene::SpriteLayers>(actor);
        REQUIRE(outfit.layers.size() == 2);
        REQUIRE(std::ranges::any_of(outfit.layers, [](const auto& layer) {
            return layer.path == "dress/hero_armour.json" && layer.swap == 1;
        }));
        fx::PaletteTables palette;
        palette.setSwap(1, fx::PaletteSwap{{{{96, 104, 124}, {120, 72, 24}}}});
        auto doll = anim::paperDoll(e->assets(), *sheet, 5, anim::Direction::W,
                                    scene::Sprite{.flip = 1}, outfit, palette);
        REQUIRE(doll.warnings.empty());
        const std::vector<std::string> expected{"base", "body", "weapon"};
        CHECK(doll.order == expected);
        return doll.image;
    };
    const auto before = preview();
#if OBSKUR_EDITOR
    const auto rewind = checkpoint(*e);
    REQUIRE(rewind);
    REQUIRE(rpg::unequip(*book, gear, "weapon", nullptr, &stats, &layers));
    CHECK(layers.find("weapon") == nullptr);
    REQUIRE(rewind());
    CHECK(preview() == before);
#endif
    const auto save = e->saveData();
    auto broken = nlohmann::json::parse(save);
    broken["party"][0]["gear"]["weapon"] = "outfit_armour";
    CHECK_FALSE(e->restoreData(broken.dump()));
    CHECK(preview() == before);
    REQUIRE(e->restoreData(save));
    CHECK(preview() == before);
}

TEST_CASE("Game Over Continue tries the next playable slot in this profile") {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "continue_recovery";
    fs::remove_all(root);
    auto e = sample(root);
    e->uiStack().pop();
    REQUIRE(e->step(3));
    REQUIRE(e->setSaveProfile("reed"));
    const auto file = [&](const char* slot) { return fs::path(e->savePrefix() + slot + ".json"); };
    const auto stamp = fs::file_time_type::clock::now();
    bool playable = true;
    SUBCASE("a removed map in the newest slot and a playable manual save") {
        e->world().setFlag("kept", true);
        REQUIRE(e->saveSlot("slot2"));
        fs::last_write_time(file("slot2"), stamp - std::chrono::hours(2));
        e->world().setFlag("route", true);
        REQUIRE(e->saveSlot("slot1"));
        fs::last_write_time(file("slot1"), stamp - std::chrono::hours(1));
    }
    SUBCASE("manual slots with equal timestamps keep their menu order") {
        REQUIRE(e->saveSlot("slot2"));
        e->world().setFlag("kept", true);
        e->world().setFlag("route", true);
        REQUIRE(e->saveSlot("slot1"));
        for (auto* slot : {"slot1", "slot2"})
            fs::last_write_time(file(slot), stamp - std::chrono::hours(1));
    }
#ifdef _WIN32
    SUBCASE("a save later in the same second takes precedence over menu order") {
        REQUIRE(e->saveSlot("slot1"));
        e->world().setFlag("kept", true);
        e->world().setFlag("route", true);
        REQUIRE(e->saveSlot("slot2"));
        // Some MinGW versions truncate both reads and writes to whole seconds.
        auto setTime = [&](const char* slot, WORD ms) {
            const SYSTEMTIME utc{2025, 1, 0, 1, 12, 0, 0, ms};
            FILETIME time{};
            REQUIRE(SystemTimeToFileTime(&utc, &time));
            const auto h = CreateFileW(file(slot).c_str(), FILE_WRITE_ATTRIBUTES, 0, nullptr,
                                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            REQUIRE(h != INVALID_HANDLE_VALUE);
            const auto written = SetFileTime(h, nullptr, nullptr, &time);
            CloseHandle(h);
            REQUIRE(written);
        };
        setTime("slot1", 100);
        setTime("slot2", 800);
    }
#endif
    SUBCASE("the newest slot can recover its own backup") {
        REQUIRE(e->saveSlot("slot1"));
        fs::last_write_time(file("slot1"), stamp - std::chrono::hours(1));
        e->world().setFlag("kept", true);
        e->world().setFlag("route", true);
        REQUIRE(e->saveSlot("autosave"));
    }
    SUBCASE("no compatible slot leaves Game Over open") {
        playable = false;
        REQUIRE(e->setSaveProfile("other"));
        REQUIRE(e->saveSlot("slot1"));
        REQUIRE(e->setSaveProfile("reed"));
    }
    auto doc = nlohmann::json::parse(e->saveData());
    doc["map"] = "maps/removed.tmj";
    const auto incompatible = file("autosave");
    REQUIRE(rpg::writeCampaign(incompatible, e->saveProfile(), doc));
    fs::last_write_time(incompatible, stamp);
    const auto bytes = readLocalText(incompatible);
    REQUIRE(bytes);
    e->world().setFlag("kept", false);
    e->world().setFlag("route", false);
    e->world().setFlag("game.over", true);
    REQUIRE(e->step(2));
    REQUIRE(e->uiStack().top());
    REQUIRE(e->uiStack().top()->name() == "game_over");
    auto* button = e->uiStack().top()->root().find("continue");
    REQUIRE(button);
    button->activate();
    REQUIRE(e->step(3));
    CHECK(e->uiStack().empty() == playable);
    CHECK(e->world().flag("game.over") == !playable);
    CHECK(e->world().flag("kept") == playable);
    CHECK(e->world().flag("route") == playable);
    CHECK(e->saveProfile() == "reed");
    CHECK(readLocalText(incompatible) == bytes);
    if (!playable) {
        REQUIRE(e->uiStack().top());
        CHECK(e->uiStack().top()->name() == "game_over");
        const auto* heading = dynamic_cast<ui::Label*>(e->uiStack().top()->root().find("heading"));
        REQUIRE(heading);
        CHECK(heading->text() == "@save.load_error");
        CHECK(e->uiStack().top()->root().find("title") != nullptr);
    }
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
    const auto players = e->players();
    auto invalid = nlohmann::json::parse(e->saveData());
    invalid["version"] = 4294967298ULL;
    CHECK_FALSE(e->restoreData(invalid.dump()));
    invalid["version"] = 2;
    invalid["world"] = R"({"maps":{"4a":{}}})";
    CHECK_FALSE(e->restoreData(invalid.dump()));
    CHECK(e->players() == players);
    CHECK(e->world().toJson() == expected);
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
    CHECK_FALSE(e->loadSlot("slot2"));
    CHECK(e->world().toJson() == expected);
    e.reset();
    // The pre-party fixture still migrates with the original system switches.
    e = sample(root, {}, true);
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
    const auto report = nlohmann::json::parse(std::ifstream(path));
    const auto steps = report.at("input").at("steps").get<int>();
    const auto& original = report.at("hashes");
    auto reject = [&](nlohmann::json checks) {
        auto changed = report;
        changed["hashes"] = std::move(checks);
        const auto file = root / "invalid.json";
        std::filesystem::create_directories(root);
        {
            std::ofstream out(file);
            out << changed;
            REQUIRE(out.good());
        }
        CHECK_FALSE(e->replayCapture(file));
    };
    auto checks = original;
    checks.erase(checks.end() - 1);
    reject(checks);
    checks = original;
    checks.erase(checks.begin());
    reject(checks);
    reject(nlohmann::json::object());
    for (const auto& extra : nlohmann::json::array({original.front(),
                                                    {0, 0},
                                                    {steps + 1, 0},
                                                    {1, -1},
                                                    {-1, 0},
                                                    {2.0, 0},
                                                    {2, 1.5},
                                                    {"1", 0},
                                                    {2},
                                                    {1, 0, 3},
                                                    1})) {
        checks = original;
        checks.push_back(extra);
        reject(checks);
    }
    REQUIRE(e->replayCapture(path));
    CHECK_FALSE(e->replayMatched());
    REQUIRE(e->step(steps - 1));
    CHECK_FALSE(e->replayMatched());
    REQUIRE(e->step(1));
    CHECK(e->replayMatched());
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
    // Neither prerequisite alone can unseal the guardian.
    SUBCASE("only the lever") {
        e->world().setFlag("crypt.lever", true);
    }
    SUBCASE("only the slimes") {
        e->world().add("crypt.slimes", 2);
    }
    e->inputDevices().keyDown(SDL_SCANCODE_J);
    REQUIRE(e->step(1));
    e->inputDevices().keyUp(SDL_SCANCODE_J);
    REQUIRE(e->step(40));
    CHECK_FALSE(e->world().flag("guardian.awake"));
    bool sealed = false;
    for (auto [actor, foe] : reg.view<rpg::Enemy>().each())
        if (foe.def == "guardian") {
            sealed = true;
            CHECK(reg.get<rpg::Stats>(actor).block.current("hp") == 24);
        }
    CHECK(sealed);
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

TEST_CASE("restore installs the same map that passed validation even when the file changes") {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "restore_map";
    fs::remove_all(root);
    fs::create_directories(root / "maps");
    const auto file = root / "maps/return.tmj";
    fs::copy_file(fs::path(OBSKUR_SOURCE_DIR) / "games/sample/maps/town.tmj", file);

    int deliveries = 0;
    auto e = sample(root / "prefs");
    e->uiStack().pop();
    e->assets().waitAll();
    REQUIRE(e->assets().vfs().mount(root));
    auto doc = nlohmann::json::parse(e->saveData());
    doc["map"] = "maps/return.tmj";
    const auto partySize = e->players().size();
    REQUIRE(partySize > 0);
    std::error_code renameError;
    e->assets().onReady<world::TiledMap>([&](assets::AssetId id, const world::TiledMap&) {
        if (e->assets().path(id) == "maps/return.tmj" && ++deliveries == 1) {
            // Simulate an editor moving the source after the first successful read.
            fs::rename(file, root / "maps/moved.tmj", renameError);
        }
    });
    e->world().setFlag("unsaved", true);
    REQUIRE(e->restoreData(doc.dump()));
    CHECK_FALSE(renameError);
    CHECK(deliveries == 1);
    REQUIRE(e->tiledMap() != nullptr);
    CHECK(e->tiledMap()->path == "maps/return.tmj");
    CHECK(e->players().size() == partySize);
    CHECK_FALSE(e->world().flag("unsaved"));
    CHECK(e->step(1));
}

TEST_CASE("restore rejects invalid positions and RNG snapshots before clearing the scene") {
    const auto root =
        std::filesystem::temp_directory_path() / "obskur_render_tests" / "restore_preflight";
    std::filesystem::remove_all(root);
    auto e = sample(root);
    e->uiStack().pop();
    REQUIRE(e->step(1));
    const auto saved = nlohmann::json::parse(e->saveData());
    REQUIRE_FALSE(saved.at("party").empty());
    e->world().setFlag("unsaved", true);
    const auto players = e->players();
    const auto before = e->saveData();
    const auto reject = [&](const nlohmann::json& invalid) {
        CHECK_FALSE(e->restoreData(invalid.dump()));
        CHECK(e->players() == players);
        CHECK(e->saveData() == before);
    };
    using Json = nlohmann::json;
    for (const auto& position :
         {Json{1, 2}, Json{1, 2, 3, 4}, Json{1, true, 3}, Json{1, 2, 1e100}}) {
        auto invalid = saved;
        invalid["party"][0]["position"] = position;
        reject(invalid);
    }
    for (const auto& rng :
         {Json{1}, Json{1, 3, 5}, Json{-1, 3}, Json{1.5, 3}, Json{0, false}, Json{0, 2}}) {
        auto invalid = saved;
        invalid["rng"] = rng;
        reject(invalid);
    }
    auto invalid = saved;
    invalid["map"] = "maps/absent.tmj";
    reject(invalid);
    auto legacy = saved;
    legacy.erase("rng");
    const auto original = e->scene().rng();
    REQUIRE(e->restoreData(legacy.dump()));
    CHECK(e->scene().rng() == original);
    auto boundary = saved;
    const auto largest = std::numeric_limits<std::uint64_t>::max();
    boundary["rng"] = {largest, largest};
    REQUIRE(e->restoreData(boundary.dump()));
    CHECK(e->scene().rng() == Rng::fromState(largest, largest));
}

TEST_CASE("restore checks character level and experience before narrowing them") {
    const auto root =
        std::filesystem::temp_directory_path() / "obskur_render_tests" / "restore_progression";
    std::filesystem::remove_all(root);
    auto e = sample(root);
    e->uiStack().pop();
    REQUIRE(e->step(1));
    using Json = nlohmann::json;
    const auto saved = Json::parse(e->saveData());
    REQUIRE(saved.at("party").at(0).contains("stats"));
    e->world().setFlag("unsaved", true);
    const auto players = e->players();
    const auto before = e->saveData();
    const auto reject = [&](const char* field, const Json& value) {
        auto invalid = saved;
        invalid["party"][0][field] = value;
        CHECK_FALSE(e->restoreData(invalid.dump()));
        CHECK(e->players() == players);
        CHECK(e->saveData() == before);
    };
    for (const auto& value : Json::array({-1, true, 1.5, "12", 1e40, 18446744073709551615ULL})) {
        reject("level", value);
        reject("xp", value);
    }
    reject("level", 0);
    reject("level", 4294967297ULL);
    auto boundary = saved;
    boundary["party"][0]["level"] = std::numeric_limits<int>::max();
    boundary["party"][0]["xp"] = std::numeric_limits<std::int64_t>::max();
    REQUIRE(e->restoreData(boundary.dump()));
    const auto current = Json::parse(e->saveData());
    CHECK(current.at("party").at(0).at("xp") == std::numeric_limits<std::int64_t>::max());
    CHECK(current.at("party").at(0).at("level") == std::numeric_limits<int>::max());
}

TEST_CASE("saved stats reject invalid modifiers and resume a timed status exactly once") {
    namespace fs = std::filesystem;
    using Json = nlohmann::json;
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "restore_effects";
    fs::remove_all(root);
    fs::create_directories(root);
    const auto project = root / "game";
    fs::copy(fs::path(OBSKUR_SOURCE_DIR) / "games/sample", project, fs::copy_options::recursive);
    fs::create_directories(project / "data/statuses");
    std::ofstream(project / "data/statuses/test.json")
        << R"({"poison":{"tickStat":"hp","tickInterval":0.1,"duration":0.15,"tickAmount":-3}})";
    auto e = sample(root / "prefs", project);
    e->uiStack().pop();
    auto& reg = e->scene().registry();
    REQUIRE(e->players().size() == 1);
    const auto hero = e->players().front();
    auto& block = reg.get<rpg::Stats>(hero).block;
    block.addModifier({"attack", rpg::ModifierKind::Flat, 2, "training", -1.0});
    auto& fx = reg.get<rpg::Statuses>(hero).effects;
    REQUIRE(fx.apply(block, "poison") == rpg::ApplyResult::Applied);
    REQUIRE(e->step(3));
    const auto saved = e->saveData();
    const auto doc = Json::parse(saved);
    const auto& member = doc.at("party").at(0);
    REQUIRE(member.at("effects").size() == 1);
    e->world().setFlag("unsaved", true);
    const auto before = e->saveData();
    const auto reject = [&](const char* field, const Json& value) {
        CAPTURE(field);
        CAPTURE(value.dump());
        auto invalid = doc;
        invalid["party"][0][field] = value;
        CHECK_FALSE(e->restoreData(invalid.dump()));
        CHECK(reg.valid(hero));
        CHECK(e->saveData() == before);
    };
    reject("stats", Json::array());
    reject("stats", {{"hp", {false, 0}}});
    reject("stats", {{"hp", {1, 2, 3}}});
    reject("mods", Json::object());
    reject("mods", Json::array({Json::array({"attack", 0, 2, "training"})}));
    reject("mods", Json::array({Json::array({"attack", 1.0, 2, "training", -1.0})}));
    reject("mods", Json::array({Json::array({"attack", 256, 2, "training", -1.0})}));
    reject("mods", Json::array({Json::array({"attack", 0, true, "training", -1.0})}));
    reject("mods", Json::array({Json::array({"unknown", 0, 2, "training", -1.0})}));
    reject("effects", Json::object());
    reject("effects", Json::array({Json::array({"poison", 1, 0.1, 0.05})}));
    auto effects = member.at("effects");
    effects.push_back(member.at("effects").at(0));
    reject("effects", effects);
    for (const auto& pair : Json::array({{0, "missing"},
                                         {1, 0},
                                         {1, 2},
                                         {1, 4294967297ULL},
                                         {2, true},
                                         {3, -1.0},
                                         {3, 0.1},
                                         {4, -1},
                                         {4, 1.5}})) {
        auto edited = member.at("effects");
        edited[0][pair[0].get<std::size_t>()] = pair[1];
        reject("effects", edited);
    }
    auto noStats = doc;
    noStats["party"][0].erase("stats");
    CHECK_FALSE(e->restoreData(noStats.dump()));
    CHECK(e->saveData() == before);

    REQUIRE(e->restoreData(saved));
    REQUIRE(e->players().size() == 1);
    const auto restored = e->players().front();
    const auto hp = [&] { return reg.get<rpg::Stats>(restored).block.current("hp"); };
    CHECK(hp() == doctest::Approx(30));
    REQUIRE(e->step(3));
    CHECK(hp() == doctest::Approx(27));
    REQUIRE(e->step(6));
    CHECK(hp() == doctest::Approx(27));
    CHECK(reg.get<rpg::Statuses>(restored).effects.active().empty());
    CHECK(reg.get<rpg::Stats>(restored).block.get("attack") == doctest::Approx(10));
}

TEST_CASE("carried items must match their definitions before the live scene changes") {
    namespace fs = std::filesystem;
    using Json = nlohmann::json;
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "carried_records";
    fs::remove_all(root);
    auto e = sample(root);
    e->uiStack().pop();
    const auto players = e->players();
    REQUIRE(players.size() == 1);
    const auto saved = Json::parse(e->saveData());
    e->world().setFlag("unsaved", true);
    const auto before = e->saveData();
    for (const auto* bag : {R"({"slots":[["potion",100]]})", R"({"slots":[["gold",1]]})",
                            R"({"slots":[],"purse":{"potion":1}})", R"({"slots":[["gone",1]]})",
                            R"({"slots":[["key",1]],"quick":["key",""]})",
                            R"({"slots":[],"purse":{"gone":9223372036854775807}})"}) {
        CAPTURE(std::string(bag));
        auto invalid = saved;
        invalid["party"][0]["inventory"] = bag;
        CHECK_FALSE(e->restoreData(invalid.dump()));
        CHECK(e->players() == players);
        CHECK(e->saveData() == before);
    }
    auto valid = saved;
    valid["party"][0]["inventory"] =
        R"({"slots":[["potion",99]],"purse":{"gold":9223372036854775807}})";
    REQUIRE(e->restoreData(valid.dump()));
    REQUIRE(e->players().size() == 1);
    const auto& bag = e->scene().registry().get<rpg::Inventory>(e->players().front());
    CHECK(bag.count("potion") == 99);
    CHECK(bag.purse().at("gold") == std::numeric_limits<std::int64_t>::max());
}

TEST_CASE("carried items in legacy saves drop whole missing balances and retain known items") {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / "obskur_render_tests" / "legacy_carried";
    fs::remove_all(root);
    auto e = sample(root, {}, true);
    auto old = nlohmann::json::parse(
        std::ifstream(fs::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/saves/v1.json"));
    old["actors"][0]["inventory"] =
        R"({"slots":[["gone",2],["key",1],["gone",3]],"quick":["gone",""],"purse":{"obsolete":9223372036854775807,"gold":7}})";
    REQUIRE(e->restoreData(old.dump()));
    REQUIRE(e->players().size() == 1);
    const auto& bag = e->scene().registry().get<rpg::Inventory>(e->players().front());
    CHECK(bag.count("key") == 1);
    CHECK(bag.count("gone") == 0);
    CHECK(bag.quickSlots()[0].empty());
    CHECK(bag.purse().size() == 1);
    CHECK(bag.purse().at("gold") == 7);
}

TEST_CASE("gameplay quick actions survive a checkpoint and stay idle under menus") {
    const auto root =
        std::filesystem::temp_directory_path() / "obskur_render_tests" / "quick_items";
    std::filesystem::remove_all(root);
    auto e = sample(root);
    e->uiStack().pop();
    auto lib = rpg::ItemLibrary::fromRecords(e->records());
    REQUIRE(lib);
    auto bag = [&]() -> rpg::Inventory& {
        return e->scene().registry().get<rpg::Inventory>(e->players().front());
    };
    bag() = rpg::Inventory(3);
    REQUIRE(bag().add(*lib, "potion", 2) == 0);
    REQUIRE(bag().assignQuick(*lib, 0, "potion"));
    REQUIRE(bag().assignQuick(*lib, 1, "potion"));
    auto data = e->saveData();
    bag().remove("potion", 2);
    REQUIRE(e->restoreData(data));
    REQUIRE(bag().quickSlots()[1] == "potion");
    auto& block = e->scene().registry().get<rpg::Stats>(e->players().front()).block;
    block.setCurrent("hp", 2);
    auto& dev = e->inputDevices();
    e->uiStack().push("paused").pausesWorld = true;
    dev.keyDown(SDL_SCANCODE_1);
    REQUIRE(e->step(1));
    dev.keyUp(SDL_SCANCODE_1);
    e->uiStack().pop();
    REQUIRE(e->step(1));
    CHECK(bag().count("potion") == 2);
    dev.keyDown(SDL_SCANCODE_1);
    REQUIRE(e->step(4));
    dev.keyUp(SDL_SCANCODE_1);
    CHECK(bag().count("potion") == 1);
    CHECK(block.current("hp") == 22);
    dev.gamepadButton(SDL_GAMEPAD_BUTTON_RIGHT_STICK, true);
    REQUIRE(e->step(1));
    dev.gamepadButton(SDL_GAMEPAD_BUTTON_RIGHT_STICK, false);
    CHECK(block.current("hp") == 30);
    CHECK(bag().count("potion") == 0);
    CHECK(bag().quickSlots()[0].empty());
    CHECK(bag().quickSlots()[1].empty());
}

} // namespace
