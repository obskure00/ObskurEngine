#include "editor/actor_panel.hpp"
#include "editor/debug_overlay.hpp"
#include "rpg/record_links.hpp"
#include "rpg/records.hpp"
#include "sim/anim/animator.hpp"
#include "sim/anim/sprite_sheet.hpp"
#include "sim/assets/vfs.hpp"
#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <filesystem>
#include <ostream>

TEST_CASE("actor panel runs a draft cast, shows the selected sheet and opens its ability form") {
    using namespace obskur;
    struct Context {
        ImGuiContext* saved = ImGui::GetCurrentContext();
        ~Context() {
            ImGui::DestroyContext();
            ImGui::SetCurrentContext(saved);
        }
    } context;
    ImGui::SetCurrentContext(ImGui::CreateContext());
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1280, 1600};
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    const auto root = std::filesystem::path(OBSKUR_SOURCE_DIR) / "games/belfry";
    assets::Vfs vfs;
    REQUIRE(vfs.mount(root));
    data::Records registry;
    rpg::registerRecords(registry);
    data::RecordDb db(registry, vfs, root, rpg::recordGrammar());
    REQUIRE(db.setField("AbilityDef", "toll", "clip", scene::FieldValue::ofText("cast")));
    auto sheet = anim::parseAseprite(R"({
        "frames":[
            {"frame":{"x":0,"y":0,"w":1,"h":1},"duration":100},
            {"frame":{"x":1,"y":0,"w":1,"h":1},"duration":200}],
        "meta":{"image":"test.png","frameTags":[
            {"name":"rest","from":0,"to":0,"direction":"forward"},
            {"name":"cast","from":0,"to":1,"direction":"forward"}]}
    })",
                                     "actor");
    REQUIRE(sheet);
    sheet->albedo = assets::Image(2, 1);
    sheet->albedo.set(0, 0, {17, 23, 29, 255});
    sheet->albedo.set(1, 0, {31, 37, 43, 255});
    anim::Animator animator;
    animator.play("rest");
    REQUIRE(anim::advance(animator, *sheet, 0.01f, [](const auto&, int) {}) == 0);
    editor::InspectorOverlayInfo inspector;
    inspector.animator = &animator;
    inspector.sheet = &*sheet;
    editor::ActorPanel panel;
    editor::RecordPanel selection;
    selection.type = "EnemyDef";
    selection.record = "warden";
    ImGuiWindow* child = nullptr;
    auto draw = [&](ImVec2 pos, bool down) {
        io.AddMousePosEvent(pos.x, pos.y);
        io.AddMouseButtonEvent(0, down);
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({860, 1500});
        ImGui::Begin("Database");
        panel.draw(db, selection, inspector);
        child = ImGui::GetCurrentWindow()->DC.ChildWindows.front();
        ImGui::End();
        ImGui::Render();
    };
    draw({}, false);
    draw({}, false);
    REQUIRE(child);
    auto click = [&](const char* name, float x) {
        const auto start = child->DC.CursorStartPos;
        for (float y = 4; y < 500; y += 6) {
            ImVec2 pos{start.x + x, start.y + y};
            draw(pos, false);
            if (ImGui::GetCurrentContext()->HoveredId != child->GetID(name)) continue;
            draw(pos, true);
            draw(pos, false);
            return true;
        }
        return false;
    };
    REQUIRE(click("Run trial", 8));
    REQUIRE_MESSAGE(panel.trial, panel.error);
    CHECK(panel.trial->ability == "toll");
    REQUIRE(panel.trial->area);
    // Inspect the editor cursor independently of the live actor's idle clip.
    auto abilityId = child->GetID("toll");
    child->StateStorage.SetInt(ImHashStr("previewPosition", 0, abilityId), 1);
    draw({}, false);
    const auto visible = [&] {
        for (const auto& v : child->DrawList->VtxBuffer)
            if (v.col == IM_COL32(31, 37, 43, 255)) return true;
        return false;
    };
    CHECK(visible());
    CHECK(animator.clip == "rest");
    CHECK(animator.position == 0);
    CHECK(animator.elapsedUs == 10000);
    inspector.sheet = nullptr;
    draw({}, false);
    CHECK_FALSE(visible());
    const auto x = ImGui::CalcTextSize("Brain").x + 2 * ImGui::GetStyle().FramePadding.x +
                   ImGui::GetStyle().ItemSpacing.x + 8;
    REQUIRE(click("Ability", x));
    CHECK(panel.openForm);
    CHECK(selection.type == "AbilityDef");
    CHECK(selection.record == "toll");
    panel.setup.seed = -1;
    REQUIRE(click("Run trial", 8));
    CHECK_FALSE(panel.trial);
    CHECK_FALSE(panel.error.empty());
    CHECK(db.dirty());
}
