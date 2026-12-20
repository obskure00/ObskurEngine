#include "editor/debug_overlay.hpp"
#include "editor/timeline_panel.hpp"

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <filesystem>
#include <fstream>

namespace {
using namespace obskur;
TEST_CASE("timeline panel opens a project, edits, saves and launches the saved sequence") {
    namespace fs = std::filesystem;
    struct Context {
        ImGuiContext* saved = ImGui::GetCurrentContext();
        fs::path folder = fs::temp_directory_path() / "obskur_render_tests" / "timeline-panel";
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
    fs::create_directories(context.folder);
    std::ofstream(context.folder / "game.json") << "{}";
    assets::Vfs vfs;
    REQUIRE(vfs.mount(context.folder));
    std::string launched;
    editor::OverlayFrame frame;
    frame.world.files = &vfs;
    frame.playTimeline = [&](std::string_view id) {
        launched = id;
        return std::string{};
    };
    bool open = true;
    std::shared_ptr<editor::TimelineEditor> panelState;
    const auto draw = [&](ImVec2 pos, bool down) {
        io.AddMousePosEvent(pos.x, pos.y);
        io.AddMouseButtonEvent(0, down);
        ImGui::NewFrame();
        editor::drawTimelineEditor(frame, panelState, open);
        ImGui::Render();
    };
    draw({}, false);
    draw({}, false);
    REQUIRE(panelState);
    auto* panel = ImGui::FindWindowByName("Cutscene timeline");
    REQUIRE(panel);
    auto click = [&](const char* name) {
        auto start = panel->DC.CursorStartPos;
        for (float y = 8; y < 368; y += 12)
            for (float x = 6; x < 810; x += 12) {
                const ImVec2 pos{start.x + x, start.y + y};
                draw(pos, false);
                if (ImGui::GetCurrentContext()->HoveredId != panel->GetID(name)) continue;
                draw(pos, true);
                draw(pos, false);
                return true;
            }
        return false;
    };
    REQUIRE(click("Open / new"));
    auto& doc = panelState->session;
    REQUIRE(doc.id() == "welcome");
    panelState->tick = 8;
    REQUIRE(click("Add cue"));
    REQUIRE(doc.cues().size() == 1);
    CHECK(doc.cues()[0].at == 8);
    CHECK(doc.dirty());
    REQUIRE(click("Undo"));
    CHECK(doc.cues().empty());
    REQUIRE(click("Redo"));
    CHECK(doc.cues().size() == 1);
    REQUIRE(click("Save"));
    CHECK_FALSE(doc.dirty());
    CHECK(fs::is_regular_file(context.folder / "timeline-welcome.json"));
    REQUIRE(click("Play in game"));
    CHECK(launched == "welcome");
    REQUIRE(click("Remove"));
    CHECK(doc.cues().empty());
    REQUIRE(click("Save"));
    CHECK(doc.dirty());
    CHECK_FALSE(panelState->message.empty());
}
} // namespace
