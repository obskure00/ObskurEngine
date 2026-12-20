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

TEST_CASE("combat effects preview resolves sockets and pauses on missing or hidden attachments") {
    using namespace obskur;
    anim::Frame source;
    source.size = {20, 30};
    source.pivot = {10, 28};
    source.slices.push_back({"attach:hand", {12, 10, 3, 3}, {13, 11}, {}});
    CHECK(editor::effectAnchor(source, "", false, {10, 28}) == glm::vec2(10, 28));
    CHECK(editor::effectAnchor(source, "attach:hand", false, {10, 28}) == glm::vec2(13, 11));
    CHECK(editor::effectAnchor(source, "attach:hand", true, {9, 28}) == glm::vec2(6, 11));
    CHECK(editor::effectAnchor(source, "attach:hand", true, {16, 32}) == glm::vec2(13, 15));
    CHECK_FALSE(editor::effectAnchor(source, "attach:other", true, {9, 28}));
    auto invalid = source;
    invalid.slices.front().pivot.x = 20;
    CHECK_FALSE(editor::effectAnchor(invalid, "attach:hand", false, {10, 28}));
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
    io.DisplaySize = {800, 900};
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    editor::EffectEditor panel;
    rpg::EffectPreset p;
    p.attachment = "attach:hand";
    REQUIRE(panel.sequence.configure(p));
    const auto draw = [&](bool open, bool decal) {
        ImGui::NewFrame();
        ImGui::SetNextWindowSize({540, 820});
        ImGui::Begin("Effect preview");
        ImGui::SetNextItemOpen(open, ImGuiCond_Always);
        panel.controls(source, "");
        auto* list = ImGui::GetWindowDrawList();
        const auto before = list->VtxBuffer.Size;
        const auto pos = ImGui::GetWindowPos();
        panel.paint({pos.x + 180, pos.y + 530}, 2, decal);
        const auto added = list->VtxBuffer.Size - before;
        ImGui::End();
        ImGui::Render();
        return added;
    };
    draw(true, false);
    REQUIRE(panel.sequence.cast());
    CHECK(draw(true, false) > 0);
    CHECK(draw(true, true) == 0);
    source.slices.clear();
    draw(true, false);
    CHECK(panel.sequence.emitters() == 0);
    p.attachment.clear();
    p.kind = rpg::EffectKind::Decal;
    REQUIRE(panel.sequence.configure(p));
    REQUIRE(panel.sequence.cast());
    CHECK(draw(true, false) == 0);
    CHECK(draw(true, true) > 0);
    CHECK(draw(false, true) == 0);
    CHECK(panel.sequence.emitters() == 0);
}
