#include "editor/timeline_panel.hpp"
#include "editor/debug_overlay.hpp"
#include "editor/project_root.hpp"
#include <algorithm>
#include <format>
#include <imgui.h>
#include <imgui_stdlib.h>

namespace obskur::editor {
namespace {
using rpg::Cue;
using rpg::Track;
using rpg::trackNames;
void toolbar(TimelineEditor& e, const OverlayFrame& frame, const std::filesystem::path& project) {
    auto& doc = e.session;
    ImGui::SetNextItemWidth(154);
    ImGui::InputText("ID", &e.name);
    ImGui::SameLine();
    if (ImGui::Button("Open / new")) {
        if (doc.open(project, e.name)) {
            e.selected = -1;
            e.message.clear();
        } else
            e.message = "Save or undo edits first. Check the ID and file format.";
    }
    if (doc.id().empty()) return;
    if (doc.project() != project) {
        ImGui::TextDisabled("Return to the original project to edit this timeline.");
        return;
    }
    ImGui::SameLine();
    if (ImGui::Button("Undo")) doc.undo();
    ImGui::SameLine();
    if (ImGui::Button("Redo")) doc.redo();
    ImGui::SameLine();
    if (ImGui::Button("Recover"))
        e.message = doc.recover() ? "Recovered. Save to publish." : "No matching recovery";
    ImGui::SameLine();
    if (ImGui::Button("Save")) {
        switch (doc.save()) {
        case MapSave::Saved:
            e.message = "Saved";
            break;
        case MapSave::Unchanged:
            e.message = "Unchanged";
            break;
        case MapSave::Conflict:
            e.message = "Disk changed. Draft kept in .obskur-pending.";
            break;
        case MapSave::RecoveryPending:
            e.message = "Check the pending edit before saving.";
            break;
        default:
            e.message = "Cannot save. Check cues and write permissions.";
            break;
        }
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!frame.playTimeline || doc.dirty() || doc.cues().empty());
    if (ImGui::Button("Play in game")) {
        e.message = frame.playTimeline(doc.id());
        if (e.message.empty()) e.message = "Started. Close F1 for game input.";
    }
    ImGui::EndDisabled();
    ImGui::Text("%s%s    Playback changes the live game, including rewards.",
                rpg::timelinePath(doc.id()).c_str(), doc.dirty() ? " *" : "");
}
void lanes(TimelineEditor& e) {
    const auto& cues = e.session.cues();
    int ticks = std::max(120, e.tick);
    for (const auto& c : cues) ticks = std::max(ticks, c.at + c.duration);
    const auto pos = ImGui::GetCursorScreenPos();
    float width = std::max(120.f, ImGui::GetContentRegionAvail().x - 100.f);
    auto* draw = ImGui::GetWindowDrawList();
    const float scale = width / float(ticks);
    for (std::size_t row = 0; row < trackNames.size(); ++row) {
        const auto top = pos.y + float(row) * 23;
        draw->AddText({pos.x, top + 3}, IM_COL32_WHITE, trackNames[row].data());
        draw->AddRectFilled({pos.x + 94, top}, {pos.x + 94 + width, top + 21},
                            IM_COL32(42, 52, 66, 255));
    }
    for (std::size_t i = 0; i < cues.size(); ++i) {
        const auto& c = cues[i];
        const ImVec2 a{pos.x + 94 + float(c.at) * scale, pos.y + 23 * float(c.track)};
        const ImVec2 b{a.x + std::max(6.f, float(c.duration) * scale), a.y + 21};
        draw->AddRectFilled(
            a, b, e.selected == int(i) ? IM_COL32(212, 153, 59, 255) : IM_COL32(42, 122, 142, 255),
            3);
        if (b.x - a.x > 22)
            draw->AddText({a.x + 4, a.y + 3}, IM_COL32_WHITE, std::to_string(i + 1).c_str());
        if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(a, b)) {
            ImGui::SetTooltip("Cue %d at %d for %d ticks", int(i + 1), c.at, c.duration);
            if (ImGui::IsMouseClicked(0)) e.selected = int(i);
        }
    }
    const float x = pos.x + 94 + float(e.tick) * scale;
    draw->AddLine({x, pos.y}, {x, pos.y + 230}, IM_COL32_WHITE);
    ImGui::Dummy({width + 94, 230});
}
void edit(TimelineEditor& e) {
    auto& doc = e.session;
    auto cues = doc.cues();
    ImGui::SetNextItemWidth(128);
    if (ImGui::BeginCombo("Track", trackNames[std::size_t(e.track)].data())) {
        for (std::size_t i = 0; i < trackNames.size(); ++i)
            if (ImGui::Selectable(trackNames[i].data(), int(i) == e.track)) e.track = int(i);
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(132);
    ImGui::InputInt("Tick", &e.tick);
    e.tick = std::clamp(e.tick, 0, rpg::maxTimelineTicks);
    ImGui::SameLine();
    if (ImGui::Button("Add cue") && cues.size() < 128) {
        Cue c;
        c.track = Track(e.track);
        c.at = e.tick;
        if (c.track == Track::Reward || c.track == Track::Talk) c.duration = 0;
        if (c.track == Track::Fade) c.value = "out";
        e.selected = int(cues.size());
        cues.push_back(c);
    }
    if (!cues.empty()) {
        e.selected = std::clamp(e.selected, 0, int(cues.size()) - 1);
        auto label = [&](int i) {
            const auto& c = cues[std::size_t(i)];
            return std::format("{}  {} @ {}", i + 1, trackNames[std::size_t(c.track)], c.at);
        };
        ImGui::SameLine();
        ImGui::SetNextItemWidth(176);
        if (ImGui::BeginCombo("Cue", label(e.selected).c_str())) {
            for (int i = 0; i < int(cues.size()); ++i)
                if (ImGui::Selectable(label(i).c_str(), i == e.selected)) e.selected = i;
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        bool remove = ImGui::Button("Remove");
        auto& c = cues[std::size_t(e.selected)];
        auto t = c.track;
        auto number = [](const char* title, int& n, int min, int max) {
            ImGui::SetNextItemWidth(138);
            ImGui::InputInt(title, &n);
            n = std::clamp(n, min, max);
        };
        number("Start", c.at, 0, rpg::maxTimelineTicks);
        if (t != Track::Reward && t != Track::Talk) {
            ImGui::SameLine();
            number("Length (fixed ticks)", c.duration, 1, rpg::maxTimelineTicks);
        }
        if (t == Track::Move || t == Track::Speech || t == Track::Talk || t == Track::Animation)
            ImGui::InputText("Actor name", &c.actor);
        if (t == Track::Camera || t == Track::Move) {
            number("X", c.x, -1000000, 1000000);
            ImGui::SameLine();
            number("Y", c.y, -1000000, 1000000);
            if (t == Track::Move) {
                ImGui::SameLine();
                number("Speed", c.speed, 1, 10000);
            }
        } else if (t == Track::Reward) {
            ImGui::InputText("Grant ID", &c.grant);
            ImGui::InputText("World counter", &c.value);
            number("Amount", c.amount, 1, 1000000);
        } else {
            const char* field = t == Track::Animation ? "Clip"
                                : t == Track::Talk    ? "Knot"
                                : t == Track::Speech  ? "Text"
                                : t == Track::Fade    ? "in / out"
                                                      : "Audio file";
            ImGui::InputText(field, &c.value);
        }
        if (remove) cues.erase(cues.begin() + e.selected);
    }
    if (doc.replace(std::move(cues))) e.message.clear();
    auto plan = rpg::compileTimeline(doc.cues());
    if (!plan) ImGui::TextWrapped("%s", plan.error.c_str());
}
} // namespace
void drawTimelineEditor(const OverlayFrame& frame, std::shared_ptr<TimelineEditor>& state,
                        bool& open) {
    ImGui::SetNextWindowSize({860, 564}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Cutscene timeline", &open)) {
        if (!state) state = std::make_shared<TimelineEditor>();
        auto& e = *state;
        auto project = projectRoot(frame.world.files);
        if (project.empty())
            ImGui::TextDisabled("Open a game project first.");
        else {
            toolbar(e, frame, project);
            if (!e.message.empty()) ImGui::TextWrapped("%s", e.message.c_str());
            if (!e.session.id().empty() && e.session.project() == project) {
                lanes(e);
                edit(e);
            }
        }
    }
    ImGui::End();
}
} // namespace obskur::editor
