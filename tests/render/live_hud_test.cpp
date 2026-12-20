#include "app/game_project.hpp"
#include "render_fixture.hpp"
#include "rpg/abilities/abilities.hpp"
#include "rpg/party/party.hpp"
#include "rpg/quests/quests.hpp"
#include "rpg/stats/stats.hpp"
#include "sim/scene/components.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>

namespace {
using namespace obskur;
namespace fs = std::filesystem;
struct HudProject {
    fs::path root;
    explicit HudProject(std::string name) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = fs::temp_directory_path() / ("obskur-hud-" + name + "-" + std::to_string(stamp));
        REQUIRE(fs::create_directory(root));
        REQUIRE(fs::create_directory(root / "portraits"));
    }
    void write(std::string_view text) const {
        std::ofstream(root / "hud.json", std::ios::binary) << text;
    }
    ~HudProject() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};
ui::HudLayout custom() {
    ui::HudLayout layout;
    layout.components = {{.name = "row", .size = {70, 16}, .frame = "none"},
                         {.name = "box", .size = {24, 24}, .frame = "button"}};
    layout.nodes = {{"portrait", 1, -1, ui::Anchor::TopLeft, {4, 4}, ""},
                    {"health", 0, -1, ui::Anchor::TopLeft, {32, 4}, "", "hp"},
                    {"mp", 0, -1, ui::Anchor::TopLeft, {32, 24}, ""},
                    {"quest", 0, -1, ui::Anchor::TopRight, {-4, 4}, ""},
                    {"target", 0, -1, ui::Anchor::Top, {0, 4}, ""},
                    {"slot1", 1, -1, ui::Anchor::BottomRight, {-4, -4}, ""},
                    {"slot2", 1, -1, ui::Anchor::BottomRight, {-32, -4}, ""},
                    {"hint", 0, -1, ui::Anchor::BottomLeft, {4, -4}, "Caption"}};
    return layout;
}

TEST_CASE("HUD swaps party leader and finishes a quest during cooldown, then reloads cleanly") {
    HudProject project("party");
    auto layout = custom();
    layout.nodes.push_back({"tracking", 0, 3, ui::Anchor::Centre, {}, "!"});
    const auto source = fs::path(OBSKUR_SOURCE_DIR);
    const auto e = test::makeRenderEngine(
        test::RenderEngineDesc{.window = {960, 540}, .resolution = {320, 180}});
    auto& vfs = e->assets().vfs();
    REQUIRE(vfs.mount(source / "assets"));
    REQUIRE(vfs.mount(source / "tests/fixtures/quests"));
    REQUIRE(vfs.mount(project.root));
    REQUIRE(e->records().load(vfs).empty());
    REQUIRE_FALSE(e->reloadHud());
    const ui::Colour red{240, 14, 20, 255}, blue{20, 55, 225, 255};
    REQUIRE(assets::savePng(assets::Image(4, 4, red), project.root / "portraits/a.png"));
    REQUIRE(assets::savePng(assets::Image(4, 4, blue), project.root / "portraits/b.png"));
    REQUIRE(assets::savePng(assets::Image(6, 6, red), project.root / "spear.png"));
    project.write(*ui::serializeHud(layout));
    REQUIRE(e->pollHotReload() > 0);

    auto& scene = e->scene();
    auto& reg = scene.registry();
    rpg::Party party(scene);
    std::vector<rpg::StatDef> stats(2);
    stats[0].id = "hp";
    stats[1].id = "mp";
    for (auto& d : stats) {
        d.value = 40;
        d.resource = true;
    }
    auto sheet = rpg::StatSheet::build(stats);
    REQUIRE(sheet);
    const auto shared = std::make_shared<const rpg::StatSheet>(std::move(*sheet));
    const auto member = [&](std::string key, double hp) {
        const auto who = scene.spawn({0, 0, 0});
        reg.emplace<rpg::PartyMember>(who, rpg::PartyMember{.name = key, .brain = "", .key = key});
        auto& block = reg.emplace<rpg::Stats>(who, rpg::Stats{rpg::StatBlock(shared)}).block;
        block.setCurrent("hp", hp);
        block.setCurrent("mp", 40 - hp);
        REQUIRE(party.join(who));
        return who;
    };
    const auto a = member("a", 30);
    const auto b = member("b", 10);
    auto& first = reg.emplace<rpg::Abilities>(a);
    first.bindings = "attack spear";
    first.cooldowns["spear"] = 1.f;
    reg.emplace<rpg::Abilities>(b).bindings = "attack bolt";
    std::vector<rpg::AbilityDef> defs(2);
    defs[0].id = "spear";
    defs[0].icon = "spear.png";
    defs[1].id = "bolt";
    defs[1].icon = "missing.png";
    for (auto& d : defs) {
        d.effects = "area";
        d.cooldown = 2;
    }
    auto library = rpg::AbilityLibrary::build(defs, {});
    REQUIRE(library);
    auto target = scene.spawn({3, 4, 0});
    HudDesc hud;
    hud.enabled = true;
    hud.abilities = &*library;
    hud.boss = [&] { return rpg::BossBar{.entity = target, .name = "Bell", .fraction = .6f}; };
    hud.charges = [&](entt::entity actor, std::string_view id) {
        return actor == a && id == "spear" ? 3 : -1;
    };
    e->setHud(hud);
    REQUIRE(e->quests().start("rats"));
    e->quests().track("rats");
    REQUIRE(e->step(1));
    const auto field = [&](const char* id) -> const ui::HudContent& {
        return e->lastHud().bound.at(id);
    };
    REQUIRE(e->lastHud().leader == a);
    CHECK(e->lastHud().bound.size() == layout.nodes.size());
    CHECK(field("health").fraction == .75f);
    CHECK(field("mp").fraction == .25f);
    CHECK(field("target").fraction == .6f);
    CHECK(field("target").label == "Bell");
    CHECK(field("quest").label.find("Rat trouble") != std::string::npos);
    CHECK(field("slot1").charges == 3);
    CHECK(field("slot1").cooldown == .5f);
    REQUIRE(field("slot1").icon);
    CHECK_FALSE(field("slot2").icon);
    CHECK_FALSE(field("slot2").charges);
    CHECK(field("hint").label == "Caption");
    CHECK(e->lastUi().at(14, 14) == red);
    CHECK(e->lastUi().at(297, 158) == red);
    CHECK(e->lastUi().at(311, 158) != red); // right half is shaded
    REQUIRE(field("portrait").icon);
    auto preferences = e->settings();
    preferences.numberedSlots = preferences.highContrast = true;
    e->setSettings(preferences);
    REQUIRE(e->step(1));
    CHECK_FALSE(field("slot1").icon);
    CHECK(field("slot1").label == "1");
    CHECK(field("slot1").charges == 3);
    CHECK(field("slot1").cooldown == .5f);
    CHECK(field("portrait").icon.has_value());
    CHECK(e->lastUi().at(297, 158) != red);
    preferences.numberedSlots = preferences.highContrast = false;
    e->setSettings(preferences);
    REQUIRE(e->step(1));
    REQUIRE(field("slot1").icon);
    CHECK(e->lastUi().at(297, 158) == red);
    const auto portraitTexture = field("portrait").icon->texture;
    REQUIRE(party.setLeader(b));
    REQUIRE(e->quests().advance("rats"));
    REQUIRE(e->quests().state("rats") == rpg::QuestState::Completed);
    reg.destroy(target);
    REQUIRE(e->step(0));
    CHECK(e->lastHud().leader == b);
    CHECK(field("health").fraction == .25f);
    CHECK(field("mp").fraction == .75f);
    CHECK_FALSE(field("target").visible);
    CHECK_FALSE(field("target").fraction);
    CHECK_FALSE(field("quest").visible);
    CHECK_FALSE(field("tracking").visible);
    CHECK(field("quest").label.empty());
    CHECK(e->lastHud().questLine.empty());
    CHECK_FALSE(field("slot1").icon);
    CHECK(field("slot1").label == "?");
    CHECK(field("slot1").charges == 0);
    CHECK(field("slot1").cooldown == 0);
    CHECK(e->lastUi().at(14, 14) == blue);
    REQUIRE(field("portrait").icon);
    CHECK(field("portrait").icon->texture == portraitTexture);
    CHECK(e->lastUi().at(250, 9).a == 0);
    CHECK(e->lastUi().at(160, 10).a == 0);
    CHECK(reg.get<rpg::Abilities>(a).cooldowns.at("spear") == 1.f);

    REQUIRE(assets::savePng(assets::Image(4, 4, blue), project.root / "missing.png"));
    auto edited = layout;
    edited.nodes[7].label = "Now";
    project.write(*ui::serializeHud(edited));
    REQUIRE(e->pollHotReload() > 0);
    REQUIRE(e->step(0));
    CHECK(field("hint").label == "Now");
    CHECK(field("slot1").icon.has_value());
    CHECK(e->lastUi().at(297, 158) == blue);
    CHECK(field("quest").label.empty());
    REQUIRE(fs::remove(project.root / "missing.png"));
    REQUIRE(e->pollHotReload() > 0);
    REQUIRE(e->step(0));
    CHECK_FALSE(field("slot1").icon);
    REQUIRE(party.setLeader(a));
    hud.charges = {};
    hud.portrait = [](entt::entity) { return "absent.png"; };
    e->setHud(hud);
    REQUIRE(e->reloadHud());
    REQUIRE(e->step(0));
    CHECK(field("portrait").label == "a");
    CHECK_FALSE(field("portrait").icon);
    CHECK(field("slot1").cooldown == .5f);
    CHECK(field("slot1").charges == 0);
    reg.get<rpg::Abilities>(a).cooldowns.clear();
    REQUIRE(e->step(0));
    CHECK(field("slot1").charges == 1);
    defs[0].icon.clear();
    defs[0].name = "Thrust";
    auto named = rpg::AbilityLibrary::build(defs, {});
    REQUIRE(named);
    hud.abilities = &*named;
    hud.charges = [](entt::entity, std::string_view) -> std::optional<int> { return {}; };
    e->setHud(hud);
    REQUIRE(e->step(0));
    CHECK(field("slot1").label == "Thrust");
    CHECK_FALSE(field("slot1").icon);
    CHECK_FALSE(field("slot1").charges);
    auto invalid = *ui::serializeHud(layout);
    invalid.replace(invalid.find("\"hp\""), 4, "\"invalid\"");
    project.write(invalid);
    REQUIRE(e->pollHotReload() > 0);
    REQUIRE(e->step(0));
    CHECK(e->lastHud().bound.empty());
    CHECK_FALSE(e->lastHud().bars.empty());
    project.write(*ui::serializeHud(layout));
    REQUIRE(e->reloadHud());
    REQUIRE(e->step(0));
    CHECK_FALSE(e->lastHud().bound.empty());
    REQUIRE(fs::remove(project.root / "hud.json"));
    CHECK_FALSE(e->reloadHud());
    REQUIRE(e->step(0));
    CHECK(e->lastHud().bound.empty());
}
} // namespace

#if OBSKUR_SCRIPTING
TEST_CASE("a game with no RPG systems opts into the live HUD by supplying the layout") {
    HudProject project("minimal");
    project.write(*obskur::ui::serializeHud(custom()));
    const auto source = fs::path(OBSKUR_SOURCE_DIR);
    auto e = obskur::test::makeRenderEngine(
        obskur::test::RenderEngineDesc{.window = {480, 270}, .resolution = {240, 135}});
    auto& vfs = e->assets().vfs();
    REQUIRE(vfs.mount(source / "assets"));
    REQUIRE(vfs.mount(source / "tests/projects/minimal"));
    REQUIRE(vfs.mount(project.root));
    const auto json = vfs.readText("game.json");
    REQUIRE(json);
    auto manifest = obskur::parseManifest(*json);
    REQUIRE(manifest);
    REQUIRE(obskur::startProject(*e, *manifest));
    REQUIRE(e->step(2));
    REQUIRE(e->players().size() == 1);
    CHECK(e->lastHud().leader == e->players().front());
    CHECK(e->lastHud().bound.at("hint").label == "Caption");
    CHECK_FALSE(e->lastHud().bound.at("health").visible);
    CHECK_FALSE(e->lastHud().bound.at("slot1").charges);
}
#endif
