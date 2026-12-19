#include <doctest/doctest.h>

#include "editor/debug_overlay.hpp"
#include <imgui.h>
#include <imgui_internal.h>

namespace {
using namespace obskur;
namespace fs = std::filesystem;
TEST_CASE("world workspace ImGui drag delivers one prefab and supports marquee") {
    auto* prior = ImGui::GetCurrentContext();
    struct Context {
        ImGuiContext* saved;
        ~Context() {
            ImGui::DestroyContext();
            ImGui::SetCurrentContext(saved);
        }
    } context{prior};
    ImGui::SetCurrentContext(ImGui::CreateContext());
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1280, 720};
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    assets::Vfs files;
    REQUIRE(files.mount(fs::path(OBSKUR_SOURCE_DIR) / "games/courtyard"));
    world::TileMap terrain({.size = {20, 20}});
    editor::OverlayFrame frame;
    frame.world.files = &files;
    frame.world.terrain = &terrain;
    frame.world.path = "maps/garden.tmj";
    frame.world.folder = "prefabs";
    frame.world.origin = {-120, 64};
    frame.viewport.texture = 1;
    frame.viewport.viewSize = frame.viewport.textureSize = {240, 135};
    bool open = true;
    std::shared_ptr<editor::WorldWorkspace> w;
    auto draw = [&](ImVec2 pos, bool down) {
        io.AddMousePosEvent(pos.x, pos.y);
        io.AddMouseButtonEvent(0, down);
        ImGui::NewFrame();
        editor::drawWorld(frame, w, open);
        ImGui::Render();
    };
    draw({0, 0}, false);
    draw({0, 0}, false);
    REQUIRE(w);
    REQUIRE(w->session.document().editable());
    auto* panel = ImGui::FindWindowByName("World");
    REQUIRE(panel);
    REQUIRE(panel->DC.ChildWindows.Size == 2);
    auto src = panel->DC.ChildWindows[0]->DC.CursorStartPos;
    src.x += 28;
    src.y += 30;
    auto dest = panel->DC.ChildWindows[1]->DC.CursorStartPos;
    dest.x += 290;
    dest.y += 170;
    draw(src, false);
    draw(src, true);
    draw({src.x + 18, src.y}, true);
    draw(dest, true);
    draw(dest, true);
    draw(dest, false);
    REQUIRE(w->session.dirty());
    REQUIRE(w->session.selection().size() == 1);
    const auto id = w->session.selection().front();
    CHECK(w->kind(*w->session.document().object(id)) == w->browser.begin()->first);
    REQUIRE(w->session.undo());
    CHECK_FALSE(w->session.dirty());
    REQUIRE(w->session.redo());
    const ImVec2 a{dest.x - 160, dest.y - 105}, b{dest.x + 160, dest.y + 105};
    draw(a, false);
    draw(a, true);
    draw(b, true);
    draw(b, false);
    CHECK(w->session.selection().size() > 1);
}
} // namespace
