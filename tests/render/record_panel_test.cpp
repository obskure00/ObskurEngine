#include "editor/record_panel.hpp"
#include "sim/assets/vfs.hpp"
#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <filesystem>
#include <fstream>
#include <ostream>

namespace test_record_panel {
struct Reward {
    std::string id;
    obskur::data::Ref<Reward> next;
};
OBSKUR_RECORD(Reward, id, next)
} // namespace test_record_panel

TEST_CASE("Relationships panel previews, discards, applies and undoes a rename with the mouse") {
    namespace fs = std::filesystem;
    using namespace obskur;
    struct Context {
        ImGuiContext* saved = ImGui::GetCurrentContext();
        fs::path folder = fs::temp_directory_path() / "obskur_render_tests" / "record-panel";
        ~Context() {
            ImGui::DestroyContext();
            ImGui::SetCurrentContext(saved);
            std::error_code ec;
            fs::remove_all(folder, ec);
        }
    } context;
    ImGui::SetCurrentContext(ImGui::CreateContext());
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1280, 720};
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    fs::remove_all(context.folder);
    fs::create_directories(context.folder / "data/rewards");
    std::ofstream(context.folder / "data/rewards/test.json")
        << R"({"bell":{},"gift":{"next":"bell"}})";
    assets::Vfs vfs;
    REQUIRE(vfs.mount(context.folder));
    data::Records registry;
    registry.registerType<test_record_panel::Reward>("rewards");
    data::RecordDb db(registry, vfs, context.folder);
    editor::RecordPanel panel;
    panel.type = "Reward";
    panel.record = "bell";
    panel.newId = "chime";
    ImGuiWindow* child = nullptr;
    const auto draw = [&](ImVec2 pos, bool down) {
        io.AddMousePosEvent(pos.x, pos.y);
        io.AddMouseButtonEvent(0, down);
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({1000, 700});
        ImGui::Begin("Database");
        if (panel.drawRelationships(&db)) db.validate();
        child = ImGui::GetCurrentWindow()->DC.ChildWindows.front();
        ImGui::End();
        ImGui::Render();
    };
    draw({}, false);
    draw({}, false);
    REQUIRE(child);
    // Find a button by its actual hover ID. This adapts to text width, row
    // spacing and the number of documents in the preview.
    const auto click = [&](const char* name, float x = 8) {
        CAPTURE(name);
        const auto start = child->DC.CursorStartPos;
        for (float y = 4; y < 580; y += 6) {
            ImVec2 pos{start.x + x, start.y + y};
            draw(pos, false);
            if (ImGui::GetCurrentContext()->HoveredId != child->GetID(name)) continue;
            draw(pos, true);
            draw(pos, false);
            return true;
        }
        return false;
    };
    REQUIRE(click("Preview rename"));
    REQUIRE(panel.preview);
    CHECK_FALSE(db.dirty());
    const auto second = ImGui::CalcTextSize("Apply to open documents").x +
                        2 * ImGui::GetStyle().FramePadding.x + ImGui::GetStyle().ItemSpacing.x + 8;
    REQUIRE(click("Discard preview", second));
    CHECK_FALSE(panel.preview);
    CHECK_FALSE(db.dirty());
    REQUIRE(click("Preview rename"));
    REQUIRE(click("Apply to open documents"));
    CHECK(panel.record == "chime");
    CHECK(db.value("Reward", "gift", "next")->text == "chime");
    CHECK(db.validate().empty());
    REQUIRE(click("Undo rename"));
    CHECK(panel.record == "bell");
    CHECK(db.value("Reward", "gift", "next")->text == "bell");
    CHECK_FALSE(db.dirty());
}
