// The editor's engine panels (roadmap M10.3, ARCHITECTURE.md §17): every panel of the §17 table
// draws, and the Lights panel's mute and solo change what lights the scene.

#include "render_fixture.hpp"

#include "sim/scene/light.hpp"
#include "sim/scene/scene.hpp"

#include <doctest/doctest.h>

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
    const char* panels[] = {"Viewport", "Entities", "Inspector", "Environment", "Lights",
                            "Render",   "Physics",  "Assets",    "Console",     "Profiler"};
    for (const char* name : panels) {
        const std::string n = name;
        engine->setEditorPanels(n == "Viewport", n == "Console", n == "Entities", n == "Inspector");
        engine->setEnginePanels(n == "Profiler", n == "Render", n == "Physics", n == "Lights",
                                n == "Assets", n == "Environment");
        REQUIRE(engine->step(2));
        CHECK_MESSAGE(engine->editorPanelDrawn(name), name);
    }
#else
    CHECK_FALSE(engine->editorPanelDrawn("Viewport"));
#endif
    engine->setOverlayVisible(false);
}
