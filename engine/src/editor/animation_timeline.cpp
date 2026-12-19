#include "editor/animation_timeline.hpp"

#include "editor/debug_overlay.hpp"
#include "sim/anim/graph.hpp"

#include <imgui.h>

#include <algorithm>
#include <string>

namespace obskur::editor {

// The preview reads the sheet directly. Its cursor belongs to the ImGui context,
// so scrubbing cannot advance the scene, change facing or deliver any events.
void drawTimeline(const InspectorOverlayInfo& info) {
    if (!info.animator || !info.sheet || info.sheet->clips.empty()) return;
    if (!ImGui::CollapsingHeader("Animation timeline", ImGuiTreeNodeFlags_DefaultOpen)) return;
    const auto& a = *info.animator;
    const auto& sheet = *info.sheet;
    if (const auto* graph = info.graph) {
        ImGui::Text("State %s, step %d", graph->state().name.c_str(), graph->ticks());
        if (graph->state().period > 0)
            ImGui::TextDisabled("Markers repeat every %d steps", graph->state().period);
        for (const auto& marker : graph->state().markers) {
            ImGui::Text("%sStep %d  %s", marker.tick == graph->markerTick() ? "> " : "",
                        marker.tick, marker.event.c_str());
            if (marker.forward) {
                ImGui::SameLine();
                ImGui::Text("travel %+.2f", double(*marker.forward));
            }
        }
        for (const auto& edge : graph->transitions()) {
            if (edge.from != graph->state().name) continue;
            const auto end = edge.end ? std::to_string(*edge.end) : "open";
            ImGui::TextWrapped("%s -> %s  [%d, %s)  priority %d",
                               edge.signal.empty() ? "finish" : edge.signal.c_str(),
                               edge.to.c_str(), edge.begin, end.c_str(), edge.priority);
        }
    }
    auto& storage = *ImGui::GetStateStorage();
    const auto tagId = ImGui::GetID("previewTag");
    int tag = storage.GetInt(tagId, -1);
    const int count = static_cast<int>(sheet.clips.size());
    if (tag >= count) tag = -1;
    const auto label = [&](int i) {
        return i < 0 ? "Follow animator" : sheet.clips[static_cast<std::size_t>(i)].name.c_str();
    };
    if (ImGui::BeginCombo("Tag", label(tag))) {
        for (int i = -1; i < count; ++i) {
            if (ImGui::Selectable(label(i), tag == i)) {
                tag = i;
                storage.SetInt(tagId, i);
            }
        }
        ImGui::EndCombo();
    }
    const int index = tag < 0 ? a.clipIndex : tag;
    const auto frames = anim::timeline(sheet, index);
    if (frames.empty()) {
        ImGui::TextDisabled("No playable clip");
        return;
    }
    const auto& clip = sheet.clips[static_cast<std::size_t>(index)];
    ImGui::Text("%s%s, %lld ms per cycle", clip.name.c_str(),
                tag < 0 && a.flip ? " (mirrored)" : "",
                static_cast<long long>(frames.back().startMs + frames.back().durationMs));
    if (clip.repeat == 0)
        ImGui::TextDisabled("Loop");
    else
        ImGui::TextDisabled("Hold after %d cycle(s)", clip.repeat);
    const int last = static_cast<int>(frames.size()) - 1;
    const auto frameId = ImGui::GetID("previewPosition");
    int cursor = std::clamp(tag < 0 ? a.position : storage.GetInt(frameId), 0, last);
    if (tag >= 0 && last > 0 && ImGui::SliderInt("Position", &cursor, 0, last))
        storage.SetInt(frameId, cursor);
    const auto& selected = frames[static_cast<std::size_t>(cursor)];
    const auto& frame = sheet.frames[static_cast<std::size_t>(selected.frame)];
    const auto& image = sheet.albedo;
    // Limit draw-list size for large imports and guard a mismatched hot reload.
    if (frame.pos.x >= 0 && frame.pos.y >= 0 && frame.size.x > 0 && frame.size.y > 0 &&
        frame.size.x <= image.width - frame.pos.x && frame.size.y <= image.height - frame.pos.y) {
        const int longest = std::max(frame.size.x, frame.size.y);
        const int stride = 1 + (longest - 1) / 80;
        const float scale = std::min(128.f / float(longest), 6.f);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        auto* draw = ImGui::GetWindowDrawList();
        for (int y = 0; y < frame.size.y; y += stride) {
            for (int x = 0; x < frame.size.x; x += stride) {
                const int u = tag < 0 && a.flip ? frame.size.x - 1 - x : x;
                const auto pixel = image.at(frame.pos.x + u, frame.pos.y + y);
                if (!pixel.a) continue;
                draw->AddRectFilled({origin.x + scale * float(x), origin.y + scale * float(y)},
                                    {origin.x + scale * float(std::min(x + stride, frame.size.x)),
                                     origin.y + scale * float(std::min(y + stride, frame.size.y))},
                                    IM_COL32(pixel.r, pixel.g, pixel.b, pixel.a));
            }
        }
        ImGui::Dummy({scale * float(frame.size.x), scale * float(frame.size.y)});
    }
    for (const auto& point : frames) {
        ImGui::Text("%s %lld ms   #%d   +%d ms", &point == &selected ? ">" : " ",
                    static_cast<long long>(point.startMs), point.frame, point.durationMs);
        for (const auto& event : point.events) ImGui::BulletText("%s", event.c_str());
    }
}

} // namespace obskur::editor
