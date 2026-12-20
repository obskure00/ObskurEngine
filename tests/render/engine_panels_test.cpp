// The editor's engine panels (roadmap M10.3, ARCHITECTURE.md §17): every panel of the §17 table
// draws, and the Lights panel's mute and solo change what lights the scene.

#include "render_fixture.hpp"

#include "sim/data/record_db.hpp"
#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <ostream> // doctest prints the captured std::string through operator<< (MSVC needs it)
#include <string>

namespace scene = obskur::scene;

TEST_CASE("the Lights panel mutes and solos lights, and restores them") {
    auto engine = obskur::test::makeRenderEngine({0.1f, 0.1f, 0.1f, 1.0f});
    auto& reg = engine->scene().registry();
    const entt::entity a = engine->scene().spawn({10.0f, 10.0f, 8.0f});
    const entt::entity b = engine->scene().spawn({40.0f, 10.0f, 8.0f});
    const entt::entity c = engine->scene().spawn({70.0f, 10.0f, 8.0f});
    reg.emplace<scene::Light>(a, scene::Light{});
    reg.emplace<scene::Light>(b, scene::Light{});
    reg.emplace<scene::Light>(c, scene::Light{.enabled = false});

    engine->muteLight(a);
    CHECK_FALSE(reg.get<scene::Light>(a).enabled);
    engine->muteLight(a);
    CHECK(reg.get<scene::Light>(a).enabled);

    engine->soloLight(c); // a muted light can be soloed: it alone shines
    CHECK(engine->soloedLight() == c);
    CHECK_FALSE(reg.get<scene::Light>(a).enabled);
    CHECK_FALSE(reg.get<scene::Light>(b).enabled);
    CHECK(reg.get<scene::Light>(c).enabled);
    engine->soloLight(b); // another solo moves it
    CHECK(engine->soloedLight() == b);
    CHECK(reg.get<scene::Light>(b).enabled);
    CHECK_FALSE(reg.get<scene::Light>(c).enabled);
    engine->soloLight(b); // soloing it again ends the solo: the flags come back
    CHECK(engine->soloedLight() == entt::null);
    CHECK(reg.get<scene::Light>(a).enabled);
    CHECK(reg.get<scene::Light>(b).enabled);
    CHECK_FALSE(reg.get<scene::Light>(c).enabled);
}

TEST_CASE("every engine panel of the editor table draws") {
    auto engine = obskur::test::makeRenderEngine(obskur::test::RenderEngineDesc{
        .clearColor = {0.1f, 0.1f, 0.1f, 1.0f}, .window = {1280, 720}, .resolution = {240, 135}});
    REQUIRE(engine->assets().vfs().mount(std::string(OBSKUR_SOURCE_DIR) + "/assets"));
    const entt::entity lamp = engine->scene().spawn({60.0f, 40.0f, 8.0f});
    engine->scene().registry().emplace<scene::Light>(lamp, scene::Light{});
    engine->scene().systems().add(scene::Phase::Gameplay, "test system", [](auto&) {});
    engine->select(lamp);
    engine->setOverlayVisible(true);
    engine->setEditorPanels(true, true, true, true);
    engine->setEnginePanels(true, true, true, true, true, true);
    REQUIRE(engine->step(3)); // the default layout docks them on the first frame
#if OBSKUR_EDITOR
    // Docked panels share tabs; a tab that is not in front is not drawn, so bring each forward
    // by opening it alone.
    const char* panels[] = {"Viewport", "Entities", "Inspector", "Environment", "Lights",  "Render",
                            "Physics",  "Assets",   "Console",   "Profiler",    "Database"};
    for (const char* name : panels) {
        const std::string n = name;
        engine->setEditorPanels(n == "Viewport", n == "Console", n == "Entities", n == "Inspector");
        engine->setEnginePanels(n == "Profiler", n == "Render", n == "Physics", n == "Lights",
                                n == "Assets", n == "Environment", n == "Database");
        REQUIRE(engine->step(2));
        CHECK_MESSAGE(engine->editorPanelDrawn(name), name);
    }
#else
    CHECK_FALSE(engine->editorPanelDrawn("Viewport"));
#endif
    engine->setOverlayVisible(false);
}

namespace test_database_panel {

struct Potion {
    std::string id;
    std::string name;
    int heal = 10;
    obskur::data::Ref<Potion> next;
};
OBSKUR_RECORD(Potion, id, name, heal, next)

} // namespace test_database_panel

TEST_CASE("the Database panel draws a registered record type and edits it through the engine") {
    const auto dir = std::filesystem::temp_directory_path() / "obskur_render_tests" / "database";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "data" / "potions");
    std::ofstream(dir / "data" / "potions" / "potions.json")
        << R"({"small": {"name": "Small potion", "next": "large"}, "large": {"base": "small",
              "name": "Large potion", "heal": 40, "next": "missing"}})";
    auto engine = obskur::test::makeRenderEngine(obskur::test::RenderEngineDesc{
        .clearColor = {0.1f, 0.1f, 0.1f, 1.0f}, .window = {1280, 720}, .resolution = {240, 135}});
    REQUIRE(engine->assets().vfs().mount(dir));
    engine->records().registerType<test_database_panel::Potion>("potions");
    CHECK(engine->records().load(engine->assets().vfs()).size() == 1); // the dangling "missing"

    obskur::data::RecordDb& db = engine->recordDb();
    CHECK(db.issuesFor("large").size() == 1); // validated when it opens
    REQUIRE(db.inherit("Potion", "large", "huge"));
    REQUIRE(db.setField("Potion", "huge", "heal", scene::FieldValue::ofNumber(90.0)));
    REQUIRE(db.setField("Potion", "large", "next", scene::FieldValue::ofText("")));
    CHECK(db.validate().empty());
    CHECK(db.save().size() == 1);
    const auto* huge = engine->records().find<test_database_panel::Potion>("huge");
    REQUIRE(huge != nullptr);
    CHECK(huge->heal == 90);
    CHECK(huge->name == "Large potion");
    const auto plan = db.previewRename("Potion", "large", "greater");
    REQUIRE(plan);
    REQUIRE(db.applyRename(*plan));
    CHECK(db.base("Potion", "huge") == "greater");
    CHECK(db.value("Potion", "small", "next")->text == "greater");
    CHECK(engine->records().find<test_database_panel::Potion>("greater") == nullptr);

#if OBSKUR_EDITOR
    engine->setOverlayVisible(true);
    engine->setEditorPanels(false, false, false, false);
    engine->setEnginePanels(false, false, false, false, false, false, true);
    REQUIRE(engine->step(3));
    CHECK(engine->editorPanelDrawn("Database"));
    engine->setOverlayVisible(false);
#endif
    REQUIRE(db.undoRename());
    CHECK(db.base("Potion", "huge") == "large");
    CHECK_FALSE(db.dirty());
}
