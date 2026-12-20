// The stock dialogue screen, NPCs and barks (roadmap M14.2) at 240 × 135: walking up to an NPC
// and pressing interact starts its knot; the line types out with the portrait and name plate,
// confirm finishes it, the choices show, the menu controls pick one (an external function gives
// an item), and the last line moves on by itself and closes the screen. An NPC with barks says
// one when the player comes near.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "app/dialogue.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/items/items.hpp"
#include "sim/physics/body.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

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

std::unique_ptr<obskur::Engine> dialogueEngine() {
    auto engine =
        obskur::test::makeRenderEngine({.clearColor = {0.11f, 0.09f, 0.16f, 1.0f},
                                        .window = {480, 270},
                                        .resolution = {240, 135},
                                        .scaleMode = obskur::ScaleMode::IntegerLetterbox});
    const std::filesystem::path fixtures =
        std::filesystem::path(OBSKUR_SOURCE_DIR) / "tests" / "fixtures";
    REQUIRE(engine->assets().vfs().mount(std::filesystem::path(OBSKUR_SOURCE_DIR) / "assets"));
    REQUIRE(engine->assets().vfs().mount(fixtures));
    REQUIRE(engine->assets().vfs().mount(fixtures / "dialogue"));
    CHECK(engine->records().load(engine->assets().vfs()).empty());
    rpg::addPlayerController(engine->scene());
    return engine;
}

} // namespace

TEST_CASE("golden: an NPC conversation on the dialogue screen, driven by input") {
    auto engine = dialogueEngine();
    std::vector<rpg::ItemDef> items(1);
    items[0].id = "potion";
    items[0].name = "Potion";
    std::vector<std::string> errors;
    auto itemLib = rpg::ItemLibrary::build(items, {}, nullptr, nullptr, &errors);
    REQUIRE(itemLib.has_value());
    obskur::DialogueDesc desc;
    desc.items = std::make_shared<const rpg::ItemLibrary>(std::move(*itemLib));
    engine->dialogue().setDesc(desc);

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
    scene.camera().follow(hero, {0.0f, 0.0f});

    std::vector<std::string> ended;
    struct Listener {
        std::vector<std::string>* out;
        void talked(const rpg::Talked& t) { out->push_back("talked " + t.def); }
        void endedDialogue(const rpg::DialogueEnded&) { out->push_back("ended"); }
    } listener{&ended};
    scene.events().sink<rpg::Talked>().connect<&Listener::talked>(listener);
    scene.events().sink<rpg::DialogueEnded>().connect<&Listener::endedDialogue>(listener);

    REQUIRE(engine->step(1));
    REQUIRE(reg.get<rpg::PlayerController>(hero).focus == mira);
    tap(*engine, SDL_SCANCODE_E);
    obskur::DialogueDirector& dialogue = engine->dialogue();
    REQUIRE(dialogue.active());
    CHECK(engine->world().flag("met_mira"));
    const obskur::DialogueView& view = dialogue.view();
    CHECK(view.open);
    CHECK(view.name == "Mira");
    CHECK(view.text == "Good morning, traveller.");
    CHECK(view.portrait == "portraits/mira_smile.png");
    CHECK(view.typing);
    CHECK(view.choices.empty());
    CHECK(scene.camera().target() == mira);
    REQUIRE(ended == std::vector<std::string>{"talked mira"});

    // Halfway through typing.
    REQUIRE(engine->step(6));
    CHECK(view.typing);
    CHECK(view.revealed > 0);
    CHECK(view.revealed < 24);
    const auto typing = obskur::test::checkGolden("dialogue_typing", engine->lastUi(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(typing.passed, typing.message);

    // Resize during a line without advancing the simulation or restarting the typewriter.
    const auto revealed = view.revealed;
    const auto original = engine->settings();
    auto large = original;
    large.uiScale = 1;
    large.uiSafeInset = 10;
    engine->setSettings(large);
    REQUIRE(engine->step(0));
    REQUIRE(engine->uiStack().top());
    const auto panel = engine->uiStack().top()->root().rect();
    CHECK(panel.size.x == 480 - 20 - 8);
    CHECK(panel.pos.x == 14);
    CHECK(panel.bottom() == 270 - 14);
    CHECK(view.revealed == revealed);
    engine->setSettings(original);
    REQUIRE(engine->step(0));
    CHECK(engine->uiStack().top()->root().rect().size.x == 240 - 8);
    CHECK(view.revealed == revealed);

    // Confirm finishes the line; the choices follow.
    tap(*engine, SDL_SCANCODE_RETURN);
    CHECK_FALSE(view.typing);
    REQUIRE(view.choices.size() == 3);
    CHECK(view.choices[0] == "Ask about the crypt");
    CHECK(view.choices[1] == "Buy a potion (5 gold)");
    CHECK(view.choices[2] == "Leave");
    REQUIRE(engine->step(1));
    const auto choices = obskur::test::checkGolden("dialogue_choices", engine->lastUi(), 0,
                                                   obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(choices.passed, choices.message);

    // Down, confirm: the potion. give_item fills the bag; gold is an Ink variable.
    tap(*engine, SDL_SCANCODE_DOWN);
    tap(*engine, SDL_SCANCODE_RETURN);
    CHECK(inventory.has("potion"));
    REQUIRE(dialogue.runner() != nullptr);
    CHECK(dialogue.runner()->get("gold") == rpg::InkValue{std::int64_t{5}});
    CHECK(view.text == "Here you are.");
    CHECK(view.portrait == "portraits/mira.png");
    tap(*engine, SDL_SCANCODE_RETURN); // finish typing
    tap(*engine, SDL_SCANCODE_RETURN); // back to the greeting
    CHECK(view.text == "Good morning, traveller.");
    tap(*engine, SDL_SCANCODE_RETURN);
    REQUIRE(view.choices.size() == 2); // the potion was a once-only choice
    CHECK(view.choices[1] == "Leave");

    // Leave: "Farewell." is #auto, so it moves on by itself and the session ends.
    tap(*engine, SDL_SCANCODE_DOWN);
    tap(*engine, SDL_SCANCODE_RETURN);
    CHECK(view.text == "Farewell.");
    REQUIRE(engine->step(240));
    CHECK_FALSE(dialogue.active());
    CHECK(engine->uiStack().empty());
    CHECK(scene.camera().target() == hero);
    CHECK(ended == std::vector<std::string>{"talked mira", "ended"});

    // Talking again starts over.
    CHECK(reg.get<rpg::PlayerController>(hero).focus == mira);
    tap(*engine, SDL_SCANCODE_E);
    CHECK(dialogue.active());
    CHECK(view.text == "Good morning, traveller.");
    dialogue.end();
    CHECK(engine->uiStack().empty());
}

TEST_CASE("golden: an NPC barks when the player comes near") {
    auto engine = dialogueEngine();
    auto& scene = engine->scene();
    auto& reg = scene.registry();
    const auto hero = scene.spawn({-80.0f, 0.0f, 0.0f});
    reg.emplace<rpg::PlayerController>(hero);
    const auto guard = scene.spawn({0.0f, 0.0f, 0.0f});
    reg.emplace<rpg::Npc>(guard).def = "guard";
    scene.camera().follow(guard, {0.0f, 0.0f});

    REQUIRE(engine->step(2));
    CHECK_FALSE(reg.all_of<rpg::Bark>(guard)); // too far

    reg.get<obskur::scene::Transform>(hero).x = -30.0f;
    REQUIRE(engine->step(2));
    REQUIRE(reg.all_of<rpg::Bark>(guard));
    CHECK(reg.get<rpg::Bark>(guard).text == "Halt! Who goes there?");
    const auto bark = obskur::test::checkGolden("dialogue_bark", engine->lastUi(), 0,
                                                obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(bark.passed, bark.message);

    // It fades after its time, waits out the cooldown, then says the next one.
    REQUIRE(engine->step(200)); // 3.3 s
    CHECK_FALSE(reg.all_of<rpg::Bark>(guard));
    REQUIRE(engine->step(120)); // past the 5 s cooldown
    REQUIRE(reg.all_of<rpg::Bark>(guard));
    CHECK(reg.get<rpg::Bark>(guard).text == "Move along.");

    // Engine::bark puts a line over anyone.
    engine->bark(hero, "Hm.", 1.0f);
    CHECK(reg.get<rpg::Bark>(hero).text == "Hm.");
}

TEST_CASE("docked NPC captions wrap long words inside the safe area and expire independently") {
    auto engine = dialogueEngine();
    auto& scene = engine->scene();
    auto& reg = scene.registry();
    auto settings = engine->settings();
    settings.subtitles = true;
    settings.uiSafeInset = 8;
    engine->setSettings(settings);
    REQUIRE(engine->step(1));
    const auto empty = engine->lastUi();
    auto a = scene.spawn({0, 0, 0});
    auto b = scene.spawn({10, 10, 0});
    reg.get_or_emplace<obskur::scene::Name>(a).name = "Ada";
    engine->bark(a, "[wave]Donaudampfschifffahrtsgesellschaftskapitän[/wave]", .5f);
    engine->bark(b, "The bell!", 1.f);
    REQUIRE(engine->step(1));
    const auto both = engine->lastUi();
    CHECK(both != empty);
    auto safe = engine->uiSafeArea();
    bool outside = false;
    for (int y = 0; y < both.height; ++y)
        for (int x = 0; x < both.width; ++x)
            if (both.at(x, y) != empty.at(x, y) &&
                (!safe.contains({x, y}) || y >= safe.bottom() - 32))
                outside = true;
    CHECK_FALSE(outside);
    engine->camera().position = {100, 20};
    REQUIRE(engine->step(2));
    CHECK(engine->lastUi() == both);
    engine->uiStack().push("cover").pausesWorld = true;
    REQUIRE(engine->step(1));
    CHECK(engine->lastUi() == empty);
    engine->uiStack().pop();
    REQUIRE(engine->step(30));
    CHECK_FALSE(reg.all_of<rpg::Bark>(a));
    CHECK(reg.all_of<rpg::Bark>(b));
    CHECK(engine->lastUi() != both);
    CHECK(engine->lastUi() != empty);
    REQUIRE(engine->step(30));
    CHECK(engine->lastUi() == empty);
}
