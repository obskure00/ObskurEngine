#include <doctest/doctest.h>

#include "editor/debug_overlay.hpp"
#include "editor/geometry.hpp"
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
    SUBCASE("Geometry stamps a block and updates the route grid after undo") {
        w->geometry = std::make_shared<editor::Geometry>();
        auto& g = *w->geometry;
        g.showRoute = true;
        g.brush = editor::Brush::BlockEast;
        g.top = 80;
        g.from = {9, 9};
        g.to = {10, 9};
        draw({0, 0}, false);
        draw({0, 0}, false);
        REQUIRE(g.preview);
        REQUIRE(g.route);
        REQUIRE(g.route->cells.size() == 2);
        const auto origin = panel->DC.ChildWindows[1]->DC.CursorStartPos;
        const ImVec2 click{origin.x + 9.5f * g.zoom, origin.y + 9.5f * g.zoom};
        draw(click, false);
        draw(click, true);
        draw(click, false);
        REQUIRE(w->session.dirty());
        CHECK(g.grid.moveFloor({g.from, 0}, 0) == -1);
        REQUIRE(g.route);
        CHECK(g.route->cells.size() > 2);
        REQUIRE(w->session.undo());
        draw({0, 0}, false);
        REQUIRE(g.route);
        CHECK(g.route->cells.size() == 2);
    }
    SUBCASE("Detail brushes stamp and clear the same plan cell") {
        REQUIRE(files.mount(fs::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/meadow"));
        frame.world.path = "details.tmj";
        w = std::make_shared<editor::WorldWorkspace>(frame.world);
        w->geometry = std::make_shared<editor::Geometry>();
        auto& g = *w->geometry;
        g.brush = editor::Brush::Foliage;
        draw({0, 0}, false);
        draw({0, 0}, false);
        REQUIRE(g.preview);
        REQUIRE(g.brushes.size() == 1);
        g.biome = g.brushes.begin()->second;
        g.biome.clusterSize = 0;
        const auto origin = panel->DC.ChildWindows[1]->DC.CursorStartPos;
        const ImVec2 click{origin.x + 4.5f * g.zoom, origin.y + 4.5f * g.zoom};
        const auto stamp = [&](editor::Brush brush, int gid) {
            g.brush = brush;
            g.gid = gid;
            draw(click, false);
            draw(click, true);
            draw(click, false);
            REQUIRE(g.preview);
        };
        stamp(editor::Brush::Foliage, 201);
        REQUIRE(w->session.dirty());
        REQUIRE_FALSE(g.preview->map.cover().empty());
        CHECK(g.preview->map.cover().front().cell == glm::ivec2(4, 4));
        stamp(editor::Brush::Decal, 203);
        CHECK(g.preview->map.decor().size() == 4);
        stamp(editor::Brush::Exclude, 201);
        CHECK(g.preview->map.decor().size() == 3);
        CHECK(g.preview->map.cover().front().cell != glm::ivec2(4, 4));
        stamp(editor::Brush::Exclude, 0);
        CHECK(g.preview->map.decor().size() == 4);
        CHECK(g.preview->map.cover().front().cell == glm::ivec2(4, 4));
    }
    SUBCASE("Structure plan previews both joins and stamps a linked entrance") {
        REQUIRE(files.mount(fs::path(OBSKUR_SOURCE_DIR) / "tests/fixtures/chapel"));
        frame.world.path = "blank.tmj";
        w = std::make_shared<editor::WorldWorkspace>(frame.world);
        w->geometry = std::make_shared<editor::Geometry>();
        auto& g = *w->geometry;
        g.brush = editor::Brush::Structure;
        draw({0, 0}, false);
        REQUIRE(g.plan(w->session.document(), files));
        draw({0, 0}, false);
        const auto origin = panel->DC.ChildWindows[1]->DC.CursorStartPos;
        const ImVec2 click{origin.x + 4.5f * g.zoom, origin.y + 4.5f * g.zoom};
        draw(click, false);
        draw(click, true);
        draw(click, false);
        REQUIRE(g.preview);
        CHECK(g.preview->colliders.size() == 5);
        CHECK(w->session.selection().size() == 12);
        REQUIRE(w->session.undo());
        draw({0, 0}, false);
        REQUIRE(g.preview);
        CHECK(g.preview->colliders.empty());
    }
    SUBCASE("Prefab browser and selection") {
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
}
} // namespace
