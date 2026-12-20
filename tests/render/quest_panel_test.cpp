#include "editor/quest_panel.hpp"
#include "editor/record_panel.hpp"
#include "rpg/record_links.hpp"
#include "rpg/records.hpp"
#include "sim/assets/vfs.hpp"
#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <filesystem>
#include <ostream>

TEST_CASE("quest flow panel traces the sample, previews a conversation and opens the broken NPC") {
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
    const auto root = std::filesystem::path(OBSKUR_SOURCE_DIR) / "games/sample";
    assets::Vfs vfs;
    REQUIRE(vfs.mount(root));
    data::Records registry;
    rpg::registerRecords(registry);
    data::RecordDb db(registry, vfs, root, rpg::recordGrammar());
    editor::QuestPanel panel;
    editor::RecordPanel selection;
    selection.type = "QuestDef";
    selection.record = "crypt";
    panel.sample.npc = "mira";
    ImGuiWindow* child = nullptr;
    auto draw = [&](ImVec2 pos, bool down) {
        io.AddMousePosEvent(pos.x, pos.y);
        io.AddMouseButtonEvent(0, down);
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({860, 1500});
        ImGui::Begin("Database");
        panel.draw(db, selection, vfs);
        child = ImGui::GetCurrentWindow()->DC.ChildWindows.front();
        ImGui::End();
        ImGui::Render();
    };
    draw({}, false);
    draw({}, false);
    REQUIRE(child);
    auto click = [&](const char* name, int row = -1, float x = 8) {
        const auto start = child->DC.CursorStartPos;
        ImGuiID id = child->GetID(name);
        if (row >= 0) id = ImHashStr(name, 0, child->GetID(row));
        for (float y = 4; y < 980; y += 7) {
            ImVec2 pos{start.x + x, start.y + y};
            draw(pos, false);
            if (ImGui::GetCurrentContext()->HoveredId != id) continue;
            draw(pos, true);
            draw(pos, false);
            return true;
        }
        return false;
    };
    REQUIRE(click("Trace stages and check knots"));
    CHECK(panel.flow.stages.size() == 2);
    CHECK(panel.knots.empty());
    REQUIRE(click("Start / restart"));
    CHECK(panel.preview.view().choices.size() == 2);
    REQUIRE(click("Choose", 2));
    CHECK(panel.preview.view().history.size() == 1);
    const auto second = ImGui::CalcTextSize("Start / restart").x +
                        2 * ImGui::GetStyle().FramePadding.x + ImGui::GetStyle().ItemSpacing.x + 8;
    REQUIRE(click("Clear run", -1, second));
    CHECK(panel.preview.view().values.empty());
    CHECK_FALSE(db.dirty());
    REQUIRE(db.setField("NpcDef", "mira", "knot", scene::FieldValue::ofText("missing")));
    panel.invalidate();
    CHECK(panel.flow.stages.empty());
    REQUIRE(click("Trace stages and check knots"));
    REQUIRE(panel.knots.size() == 1);
    REQUIRE(click("Inspect", 0));
    CHECK(panel.openForm);
    CHECK(selection.type == "NpcDef");
    CHECK(selection.record == "mira");
    CHECK(db.dirty());
}
