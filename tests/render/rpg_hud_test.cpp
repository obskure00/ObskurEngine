// The stock RPG HUD and character screen (roadmap M12.9) at 240 × 135: health and mana bars at
// their fill, the ability bar with a cooldown shade and keys, then the character screen with the
// inventory, where confirming a sword equips it and raises attack.

#include "render_fixture.hpp"
#include "support/golden.hpp"

#include "app/character_screen.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/items/equipment.hpp"
#include "rpg/items/items.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"
#include "ui/hud_layout.hpp"
#include "ui/screen.hpp"
#include "ui/widgets.hpp"

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>

namespace {

using obskur::assets::Image;
namespace rpg = obskur::rpg;

rpg::StatDef stat(std::string id, double value, bool resource = false) {
    rpg::StatDef d;
    d.id = std::move(id);
    d.value = value;
    d.resource = resource;
    return d;
}

} // namespace

TEST_CASE("golden: the RPG HUD and the character screen") {
    auto engine =
        obskur::test::makeRenderEngine({.clearColor = {0.11f, 0.09f, 0.16f, 1.0f},
                                        .window = {480, 270},
                                        .resolution = {240, 135},
                                        .scaleMode = obskur::ScaleMode::IntegerLetterbox});
    REQUIRE(
        engine->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/tests/fixtures/aseprite"));
    REQUIRE(engine->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));

    auto sheet = rpg::StatSheet::build(std::vector<rpg::StatDef>{
        stat("hp", 40.0, true), stat("mp", 20.0, true), stat("attack", 10.0)});
    REQUIRE(sheet);
    const auto stats = std::make_shared<const rpg::StatSheet>(std::move(*sheet));
    std::vector<rpg::ItemDef> items(2);
    items[0].id = "sword";
    items[0].name = "Sword";
    items[0].slot = "weapon";
    items[0].layer = "hero_sword.json";
    items[0].stackSize = 1;
    items[0].modifiers = "attack +5";
    items[1].id = "potion";
    items[1].name = "Potion";
    items[1].use = "heal hp 10";
    std::vector<std::string> errors;
    auto itemLib = rpg::ItemLibrary::build(items, {}, stats.get(), nullptr, &errors);
    REQUIRE_MESSAGE(itemLib.has_value(), (errors.empty() ? std::string() : errors.front()));
    const auto itemLibrary = std::make_shared<const rpg::ItemLibrary>(std::move(*itemLib));
    std::vector<rpg::AbilityDef> defs(2);
    defs[0].id = "slash";
    defs[0].effects = "area";
    defs[0].cooldown = 1.0;
    defs[1].id = "bolt";
    defs[1].effects = "area";
    defs[1].cooldown = 2.0;
    defs[1].cost = "mp 5";
    auto abilityLib = rpg::AbilityLibrary::build(defs, {});
    REQUIRE(abilityLib);
    const auto abilities = std::make_shared<const rpg::AbilityLibrary>(std::move(*abilityLib));

    auto& scene = engine->scene();
    auto& reg = scene.registry();
    const auto hero = scene.spawn({0.0f, 0.0f, 0.0f});
    reg.emplace<rpg::PlayerController>(hero);
    auto& block = reg.emplace<rpg::Stats>(hero, rpg::Stats{rpg::StatBlock(stats)}).block;
    block.setCurrent("hp", 30.0); // 3/4
    block.setCurrent("mp", 5.0);  // 1/4
    auto& known = reg.emplace<rpg::Abilities>(hero);
    known.known = "slash bolt";
    known.bindings = "attack slash, dodge bolt";
    known.cooldowns["bolt"] = 1.0f; // half of its 2 s left
    auto& inventory = reg.emplace<rpg::Inventory>(hero, rpg::Inventory(6));
    inventory.add(*itemLibrary, "potion", 3);
    inventory.add(*itemLibrary, "sword");
    reg.emplace<rpg::Equipment>(hero);

    obskur::HudDesc hudDesc;
    hudDesc.enabled = true;
    hudDesc.abilities = abilities.get();
    engine->setHud(hudDesc);
    REQUIRE(engine->step(1));
    const obskur::HudReport& hud = engine->lastHud();
    REQUIRE(hud.bars.size() == 2);
    CHECK(hud.bars[0] == doctest::Approx(0.75f));
    CHECK(hud.bars[1] == doctest::Approx(0.25f));
    REQUIRE(hud.abilityBoxes.size() == 2);
    CHECK(hud.abilityBoxes[1].pos.x + hud.abilityBoxes[1].size.x == 240 - 4);
    const auto golden = obskur::test::checkGolden("rpg_hud", engine->lastUi(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);

    // Numbered slots must change the glyph while leaving layout and bindings intact.
    const auto normal = engine->lastUi();
    const auto boxes = hud.abilityBoxes;
    auto prefs = engine->settings();
    prefs.numberedSlots = true;
    engine->setSettings(prefs);
    REQUIRE(engine->step(1));
    CHECK(engine->lastHud().abilityBoxes == boxes);
    const auto first = boxes.front();
    bool changed = false;
    for (int y = first.pos.y; y < first.bottom(); ++y)
        for (int x = first.pos.x; x < first.right(); ++x)
            changed |= normal.at(x, y) != engine->lastUi().at(x, y);
    CHECK(changed);
    CHECK(known.bindings == "attack slash, dodge bolt");
    prefs.numberedSlots = false;
    engine->setSettings(prefs);
    REQUIRE(engine->step(1));
    CHECK(engine->lastUi() == normal);

    // The character screen: the HUD makes way; slot 2 holds the sword.
    obskur::CharacterScreenDesc desc;
    desc.actor = hero;
    desc.items = itemLibrary;
    desc.abilities = abilities;
    desc.stats = {"hp", "mp", "attack"};
    obskur::pushCharacterScreen(*engine, std::move(desc));
    REQUIRE(engine->step(1));
    CHECK(engine->lastHud().bars.empty());
    const auto screen = obskur::test::checkGolden("rpg_character", engine->lastUi(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(screen.passed, screen.message);
    REQUIRE(engine->uiStack().top() != nullptr);
    REQUIRE(engine->uiStack().top()->setFocus("character.slot1"));
    auto* slot = engine->uiStack().top()->focus();
    REQUIRE(slot != nullptr);
    slot->activate();
    REQUIRE(reg.all_of<obskur::scene::SpriteLayers>(hero));
    const auto& layers = reg.get<obskur::scene::SpriteLayers>(hero).layers;
    REQUIRE(layers.size() == 1);
    CHECK(layers.front().path == "hero_sword.json");
    CHECK(reg.get<rpg::Equipment>(hero).item("weapon") == "sword");
    CHECK(block.get("attack") == doctest::Approx(15.0));
    CHECK_FALSE(inventory.has("sword"));

    // A bigger bag: every slot gets a button, and focusing one below the shown rows scrolls the
    // list to it.
    engine->uiStack().pop();
    inventory.setCapacity(20);
    inventory.add(*itemLibrary, "sword");
    obskur::CharacterScreenDesc big;
    big.actor = hero;
    big.items = itemLibrary;
    obskur::pushCharacterScreen(*engine, std::move(big));
    REQUIRE(engine->step(1));
    obskur::ui::Screen* top = engine->uiStack().top();
    REQUIRE(top != nullptr);
    auto* list = dynamic_cast<obskur::ui::ScrollView*>(top->root().find("character.slots"));
    REQUIRE(list != nullptr);
    CHECK(list->scroll == 0);
    CHECK(top->root().find("character.slot19") != nullptr);
    CHECK(top->root().find("character.slot20") == nullptr);
    REQUIRE(top->setFocus("character.slot19"));
    REQUIRE(engine->step(1));
    CHECK(list->scroll > 0);
    CHECK(list->contentHeight() > list->rect().size.y);
}

TEST_CASE("golden: the boss bar") {
    auto engine =
        obskur::test::makeRenderEngine({.clearColor = {0.11f, 0.09f, 0.16f, 1.0f},
                                        .window = {480, 270},
                                        .resolution = {240, 135},
                                        .scaleMode = obskur::ScaleMode::IntegerLetterbox});
    REQUIRE(engine->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));
    auto sheet = rpg::StatSheet::build(std::vector<rpg::StatDef>{stat("hp", 40.0, true)});
    REQUIRE(sheet);
    const auto stats = std::make_shared<const rpg::StatSheet>(std::move(*sheet));
    auto& reg = engine->scene().registry();
    const auto hero = engine->scene().spawn({0.0f, 0.0f, 0.0f});
    reg.emplace<rpg::PlayerController>(hero);
    reg.emplace<rpg::Stats>(hero, rpg::Stats{rpg::StatBlock(stats)});

    bool fighting = true;
    obskur::HudDesc hud;
    hud.enabled = true;
    hud.boss = [&]() -> std::optional<rpg::BossBar> {
        if (!fighting) return std::nullopt;
        rpg::BossBar bar;
        bar.name = "Stone Golem";
        bar.fraction = 0.6f;
        return bar;
    };
    engine->setHud(hud);
    REQUIRE(engine->step(1));
    REQUIRE(engine->lastHud().boss.has_value());
    CHECK(*engine->lastHud().boss == doctest::Approx(0.6f));
    const auto golden = obskur::test::checkGolden("rpg_boss_bar", engine->lastUi(), 0,
                                                  obskur::test::defaultGoldenConfig());
    CHECK_MESSAGE(golden.passed, golden.message);
    fighting = false;
    REQUIRE(engine->step(1));
    CHECK_FALSE(engine->lastHud().boss.has_value());
}

TEST_CASE("HUD layout previews resolve the stock frame textures, glyphs and state variants") {
    using namespace obskur;
    auto e = test::makeRenderEngine(
        test::RenderEngineDesc{.window = {640, 360}, .resolution = {320, 180}});
    REQUIRE(e->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));
    const auto* theme = e->uiTheme();
    REQUIRE(theme);
    REQUIRE(theme->font);
    const ui::HudComponent c{.name = "slot", .frame = "button"};
    const auto render = [&](ui::HudState state, std::string_view label) {
        e->ui().clear();
        ui::drawHudFrame(e->ui(), *theme, c, {{10, 10}, {26, 26}}, ui::HudLayout::Palette::Project,
                         state, label);
        REQUIRE(e->step(0));
        return e->lastUi();
    };
    const auto base = render(ui::HudState::Normal, "");
    CHECK(base.at(20, 20).a > 0);
    CHECK(base.at(9, 9).a == 0);
    const auto named = render(ui::HudState::Normal, "1");
    CHECK_FALSE(named == base);
    CHECK_FALSE(render(ui::HudState::Focused, "1") == named);
    CHECK_FALSE(render(ui::HudState::Disabled, "1") == named);
}
