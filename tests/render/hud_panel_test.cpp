#include "editor/debug_overlay.hpp"
#include "editor/hud_panel.hpp"

#include <doctest/doctest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <filesystem>
#include <fstream>

namespace {
using namespace obskur;
TEST_CASE("HUD panel creates a four-slot layout, drags once, undoes a theme and reopens") {
    namespace fs = std::filesystem;
    struct Context {
        ImGuiContext* saved = ImGui::GetCurrentContext();
        fs::path folder = fs::temp_directory_path() / "obskur_render_tests" / "hud-panel";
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
    ui::Theme theme;
    editor::OverlayFrame frame;
    frame.world.files = &vfs;
    frame.hudTheme = &theme;
    bool open = true;
    std::shared_ptr<editor::HudEditor> panelState;
    const auto draw = [&](ImVec2 pos, bool down) {
        io.AddMousePosEvent(pos.x, pos.y);
        io.AddMouseButtonEvent(0, down);
        ImGui::NewFrame();
        editor::drawHudEditor(frame, panelState, open);
        ImGui::Render();
    };
    draw({}, false);
    draw({}, false);
    REQUIRE(panelState);
    REQUIRE(panelState->session.editable());
    const auto* panel = ImGui::FindWindowByName("HUD layout");
    REQUIRE(panel);
    const auto toolbar = [&](std::string_view button) {
        auto p = panel->DC.CursorStartPos;
        for (const auto* name :
             {"Example", "Undo", "Redo", "Save", "Recover", "Reopen", "Publish"}) {
            if (button == name) break;
            p.x += ImGui::CalcTextSize(name).x + 2 * ImGui::GetStyle().FramePadding.x +
                   ImGui::GetStyle().ItemSpacing.x;
        }
        p.x += 8;
        p.y += 8;
        draw(p, false);
        draw(p, true);
        draw(p, false);
    };
    toolbar("Example");
    const auto example = editor::exampleHud();
    REQUIRE(panelState->session.layout() == example);
    const auto at = [&](float x, float y) {
        return ImVec2{panelState->origin.x + x * panelState->zoom,
                      panelState->origin.y + y * panelState->zoom};
    };
    draw(at(10, 10), false);
    draw(at(10, 10), true);
    draw(at(14, 11), true);
    draw(at(20, 18), true);
    CHECK(panelState->session.layout() == example);
    draw(at(20, 18), false);
    CHECK(panelState->session.layout().nodes[0].offset == glm::ivec2{14, 12});
    toolbar("Undo");
    CHECK(panelState->session.layout() == example);
    toolbar("Redo");
    CHECK(panelState->session.layout().nodes[0].offset == glm::ivec2{14, 12});
    auto themed = panelState->session.layout();
    const auto before = themed;
    themed.palette = ui::HudLayout::Palette::Frost;
    panelState->change(themed);
    REQUIRE(panelState->session.layout() == themed);
    toolbar("Undo");
    REQUIRE(panelState->session.layout() == before);
    for (int state = 0; state < 3; ++state) {
        panelState->preview = panelState->viewport = state;
        panelState->data = state + 1;
        draw({}, false);
        REQUIRE(ImGui::GetDrawData()->TotalVtxCount > 0);
        CHECK(panelState->session.layout() == before);
    }
    toolbar("Save");
    REQUIRE_FALSE(panelState->session.dirty());
    toolbar("Reopen");
    CHECK(panelState->selected == -1);
    CHECK(panelState->session.layout() == before);
    REQUIRE(fs::exists(context.folder / "hud.json"));
    CHECK_FALSE(fs::exists(context.folder / "hud.json.obskur-pending"));
    panelState->change(themed);
    frame.world.files = nullptr;
    draw({}, false);
    CHECK(panelState->session.layout() == themed);
    CHECK(panelState->session.dirty());
}
} // namespace
