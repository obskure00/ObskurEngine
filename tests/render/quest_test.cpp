// Quests on screen (roadmap M14.3) at 240 × 135: talking to an NPC starts a quest from Ink, the
// HUD shows the tracked quest's open objective, collecting and defeating move it on, talking
// again (Ink now reading the new stage) completes it, and the journal lists the quests with
// the focused one's details; confirm tracks another.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "app/journal_screen.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/items/items.hpp"
#include "rpg/quests/quests.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"
#include "ui/widgets.hpp"

#include <SDL3/SDL_scancode.h>
#include <doctest/doctest.h>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace rpg = obskur::rpg;

void tap(obskur::Engine& engine, SDL_Scancode key) {
    engine.inputDevices().keyDown(static_cast<std::uint16_t>(key));
    REQUIRE(engine.step(1));
    engine.inputDevices().keyUp(static_cast<std::uint16_t>(key));
    REQUIRE(engine.step(1));
}

// Talks to whoever the player faces and confirms through every line.
void talkThrough(obskur::Engine& engine) {
    tap(engine, SDL_SCANCODE_E);
    REQUIRE(engine.dialogue().active());
    for (int i = 0; i < 8 && engine.dialogue().active(); ++i) tap(engine, SDL_SCANCODE_RETURN);
    CHECK_FALSE(engine.dialogue().active());
}

} // namespace

TEST_CASE("golden: a quest from Ink to the HUD line and the journal") {
    auto engine =
        obskur::test::makeRenderEngine({.clearColor = {0.11f, 0.09f, 0.16f, 1.0f},
                                        .window = {480, 270},
                                        .resolution = {240, 135},
                                        .scaleMode = obskur::ScaleMode::IntegerLetterbox});
    const auto fixtures = std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" / "fixtures";
    REQUIRE(engine->assets().vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "assets"));
    REQUIRE(engine->assets().vfs().mount(fixtures / "quests"));
    CHECK(engine->records().load(engine->assets().vfs()).empty());
    rpg::addPlayerController(engine->scene());

    std::vector<rpg::ItemDef> defs(2);
    defs[0].id = "key";
    defs[1].id = "sage";
    auto lib = rpg::ItemLibrary::build(defs, {}, nullptr, nullptr, nullptr);
    REQUIRE(lib.has_value());
    const auto items = std::make_shared<const rpg::ItemLibrary>(std::move(*lib));
    engine->quests().setRewards({.items = items, .grantExperience = {}});

    auto& scene = engine->scene();
    auto& reg = scene.registry();
    const auto hero = scene.spawn({0.0f, 0.0f, 0.0f});
    reg.emplace<rpg::PlayerController>(hero);
    reg.emplace<obskur::physics::Body>(hero);
    auto& inventory = reg.emplace<rpg::Inventory>(hero, rpg::Inventory(6));
    const auto mira = scene.spawn({10.0f, 0.0f, 0.0f});
    reg.emplace<obskur::physics::Body>(mira); // no floor here: both fall alike
    reg.emplace<rpg::Npc>(mira).def = "mira";
    reg.emplace<rpg::Interactable>(mira,
                                   rpg::Interactable{.kind = "talk", .facingRequired = false});
    obskur::HudDesc hud;
    hud.enabled = true;
    engine->setHud(hud);
    REQUIRE(engine->step(1));
    CHECK(engine->lastHud().questLine.empty());

    // Mira's first line starts the quest (start_quest in Ink).
    talkThrough(*engine);
    rpg::QuestTracker& quests = engine->quests();
    CHECK(quests.state("crypt") == rpg::QuestState::Active);
    CHECK(quests.tracked() == "crypt");
    REQUIRE(engine->step(1));
    CHECK(engine->lastHud().questLine == "The crypt: Collect key");

    // The key, then two slimes.
    inventory.add(*items, "key");
    scene.events().enqueue(rpg::PickedUp{.collector = hero, .item = "key", .count = 1});
    scene.events().enqueue(rpg::EnemyDefeated{.enemy = "slime"});
    REQUIRE(engine->step(1));
    REQUIRE(engine->step(1));
    CHECK(engine->lastHud().questLine == "The crypt: Defeat 2 slime 1/2");
    const auto line = obskur::test::checkGolden("quest_hud", engine->lastUi(), 0,
                                                obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(line.passed, line.message);
    scene.events().enqueue(rpg::EnemyDefeated{.enemy = "slime"});
    REQUIRE(engine->step(2));
    CHECK(quests.stage("crypt") == "report");
    CHECK(engine->lastHud().questLine == "The crypt: Talk to mira");

    // Talking again: Ink reads stage 2; the talk completes the quest.
    tap(*engine, SDL_SCANCODE_E);
    REQUIRE(engine->dialogue().active());
    CHECK(engine->dialogue().view().text == "You found it! Tell me everything.");
    for (int i = 0; i < 8 && engine->dialogue().active(); ++i) tap(*engine, SDL_SCANCODE_RETURN);
    CHECK(quests.state("crypt") == rpg::QuestState::Completed);
    CHECK(engine->world().flag("crypt.done"));

    // Two more quests: herbs half done, rats failed.
    REQUIRE(quests.start("herbs"));
    REQUIRE(quests.start("rats"));
    inventory.add(*items, "sage", 2);
    quests.refresh();
    REQUIRE(quests.fail("rats"));
    REQUIRE(engine->step(1));
    CHECK(quests.tracked() == "herbs");

    // The journal: herbs (active), crypt (completed), rats (failed).
    obskur::pushJournalScreen(*engine);
    REQUIRE(engine->step(2));
    obskur::ui::Screen* top = engine->uiStack().top();
    REQUIRE(top != nullptr);
    auto* name = dynamic_cast<obskur::ui::Label*>(top->root().find("journal.name"));
    REQUIRE(name != nullptr);
    CHECK(name->text() == "Herbs for Oda");
    auto* objective = dynamic_cast<obskur::ui::Label*>(top->root().find("journal.objective0"));
    REQUIRE(objective != nullptr);
    CHECK(objective->text() == "- Collect 3 sage 2/3");
    const auto journal = obskur::test::checkGolden("quest_journal", engine->lastUi(), 0,
                                                   obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(journal.passed, journal.message);
    tap(*engine, SDL_SCANCODE_DOWN);
    REQUIRE(engine->step(1));
    CHECK(name->text() == "The crypt");
    tap(*engine, SDL_SCANCODE_DOWN);
    REQUIRE(engine->step(1));
    CHECK(name->text() == "Rat trouble");
    tap(*engine, SDL_SCANCODE_RETURN); // a failed quest cannot be tracked
    CHECK(quests.tracked() == "herbs");
    tap(*engine, SDL_SCANCODE_ESCAPE);
    CHECK(engine->uiStack().empty());
}
