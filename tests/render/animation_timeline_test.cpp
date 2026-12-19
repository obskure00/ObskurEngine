#include "editor/animation_timeline.hpp"
#include "editor/debug_overlay.hpp"
#include "sim/anim/graph.hpp"

#include <doctest/doctest.h>
#include <imgui.h>

namespace {
using namespace obskur;
TEST_CASE("animation timeline scrubs the source albedo independently and handles a changed sheet") {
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
    io.DisplaySize = {800, 600};
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    auto sheet = anim::parseAseprite(R"({
        "frames":[
            {"frame":{"x":0,"y":0,"w":1,"h":1},"duration":100},
            {"frame":{"x":1,"y":0,"w":1,"h":1},"duration":200}],
        "meta":{"image":"test.png","frameTags":[
            {"name":"rest","from":0,"to":1,"direction":"forward","data":"1:marker"}]}
    })",
                                     "timeline");
    REQUIRE(sheet);
    sheet->albedo = assets::Image(2, 1);
    sheet->albedo.set(0, 0, {17, 23, 29, 255});
    sheet->albedo.set(1, 0, {31, 37, 43, 255});
    anim::Animator a;
    a.play("rest");
    REQUIRE(anim::advance(a, *sheet, 0.01f, [](const auto&, int) {}) == 0);
    const auto draw = [&](int tag, int cursor) {
        ImGui::NewFrame();
        ImGui::SetNextWindowSize({540, 480});
        ImGui::Begin("Preview");
        auto& store = *ImGui::GetStateStorage();
        store.SetInt(ImGui::GetID("previewTag"), tag);
        store.SetInt(ImGui::GetID("previewPosition"), cursor);
        editor::InspectorOverlayInfo info{};
        info.animator = &a;
        info.sheet = &*sheet;
        editor::drawTimeline(info);
        int seen = 0;
        for (const auto& v : ImGui::GetWindowDrawList()->VtxBuffer) {
            if (v.col == IM_COL32(17, 23, 29, 255)) seen |= 1;
            if (v.col == IM_COL32(31, 37, 43, 255)) seen |= 2;
        }
        ImGui::End();
        ImGui::Render();
        return seen;
    };
    CHECK(draw(-1, 1) == 1);
    CHECK(draw(0, 1) == 2);
    CHECK(draw(0, 99) == 2);
    CHECK(draw(99, 1) == 1);
    CHECK(a.position == 0);
    CHECK(a.elapsedUs == 10000);
    sheet->albedo = assets::Image(1, 1);
    CHECK(draw(0, 1) == 0);
    sheet->clips.clear();
    CHECK(draw(0, 1) == 0);
}
} // namespace
