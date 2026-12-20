#include "editor/animation_timeline.hpp"

#include "editor/debug_overlay.hpp"
#include "sim/anim/graph.hpp"

#include <imgui.h>

#include <algorithm>
#include <string>

namespace obskur::editor {

// The preview reads the sheet directly. Its cursor belongs to the ImGui context,
// so scrubbing cannot advance the scene, change facing or deliver any events.
void drawTimeline(const InspectorOverlayInfo& info, EffectEditor* effects, bool scrubCast) {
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
        return i < 0 ? (scrubCast ? "Ability clip" : "Follow animator")
                     : sheet.clips[static_cast<std::size_t>(i)].name.c_str();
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
    int index = tag < 0 ? a.clipIndex : tag;
    bool mirror = tag < 0 && a.flip;
    auto facing = tag >= 0
                      ? sheet.clips[static_cast<std::size_t>(tag)].direction.value_or(a.direction)
                      : a.direction;
    if (info.outfit && index >= 0 && index < count) {
        const auto facingId = ImGui::GetID("outfitFacing");
        int choice = storage.GetInt(facingId);
        if (ImGui::Combo("Facing", &choice, "Current\0E\0NE\0N\0NW\0W\0SW\0S\0SE\0"))
            storage.SetInt(facingId, choice);
        if (choice > 0 && choice <= 8) {
            facing = static_cast<anim::Direction>(choice - 1);
            const auto& base = sheet.clips[static_cast<std::size_t>(index)].base;
            auto ref = sheet.findClip(base, facing);
            if (ref.clip < 0 && tag < 0 && info.graph)
                ref = sheet.findClip(base, info.graph->state().fallback);
            index = ref.clip;
            mirror = ref.flip;
        }
    }
    const auto frames = anim::timeline(sheet, index);
    if (frames.empty()) {
        ImGui::TextDisabled("No playable clip");
        return;
    }
    const auto& clip = sheet.clips[static_cast<std::size_t>(index)];
    ImGui::Text("%s%s, %lld ms per cycle", clip.name.c_str(), mirror ? " (mirrored)" : "",
                static_cast<long long>(frames.back().startMs + frames.back().durationMs));
    if (clip.repeat == 0)
        ImGui::TextDisabled("Loop");
    else
        ImGui::TextDisabled("Hold after %d cycle(s)", clip.repeat);
    const int last = static_cast<int>(frames.size()) - 1;
    const auto frameId = ImGui::GetID("previewPosition");
    int cursor = std::clamp(tag < 0 && !scrubCast ? a.position : storage.GetInt(frameId), 0, last);
    if ((tag >= 0 || scrubCast) && last > 0 && ImGui::SliderInt("Position", &cursor, 0, last))
        storage.SetInt(frameId, cursor);
    const auto& selected = frames[static_cast<std::size_t>(cursor)];
    const auto& source = sheet.frames[static_cast<std::size_t>(selected.frame)];
    glm::ivec2 pos = source.pos;
    glm::ivec2 size = source.size;
    const bool mirroredBody = mirror;
    anim::PaperDoll doll;
    if (const auto* outfit = info.outfit) {
        auto sprite = outfit->sprite;
        sprite.flip = static_cast<std::uint8_t>((sprite.flip & ~1u) | (mirror ? 1u : 0u));
        const auto swapId = ImGui::GetID("outfitSwap");
        int swap =
            std::min(storage.GetInt(swapId, -1), static_cast<int>(outfit->palette.swaps().size()));
        if (ImGui::SliderInt("Swap (-1 live)", &swap, -1,
                             static_cast<int>(outfit->palette.swaps().size())))
            storage.SetInt(swapId, swap);
        if (swap >= 0) sprite.swap = static_cast<std::uint8_t>(swap);
        doll = anim::paperDoll(outfit->assets, sheet, selected.frame, facing, sprite,
                               outfit->layers, outfit->palette);
        std::string order;
        for (const auto& layer : doll.order) {
            if (!order.empty()) order += " > ";
            order += layer;
        }
        ImGui::TextWrapped("Back to front  %s", order.c_str());
        for (const auto& warning : doll.warnings)
            ImGui::TextWrapped("Warning  %s", warning.c_str());
        pos = {};
        size = {doll.image.width, doll.image.height};
        mirror = false;
    }
    const auto& image = info.outfit ? doll.image : sheet.albedo;
    // Limit draw-list size for large imports and guard a mismatched hot reload.
    if (pos.x >= 0 && pos.y >= 0 && size.x > 0 && size.y > 0 && size.x <= image.width - pos.x &&
        size.y <= image.height - pos.y) {
        const int longest = std::max(size.x, size.y);
        const int stride = 1 + (longest - 1) / 80;
        if (effects) effects->controls(source, info.prefs);
        const bool editing = effects && effects->visible;
        // Allow the fastest impact particles to clear even an edge socket.
        const float margin = editing ? 2.f + 1.75f * float(effects->sequence.preset().reach) : 0.f;
        const float scale = editing ? std::min(240.f / (float(longest) + 2 * margin), 4.f)
                                    : std::min(128.f / float(longest), 6.f);
        const float padding = margin * scale;
        const ImVec2 top = ImGui::GetCursorScreenPos();
        const ImVec2 origin{top.x + padding, top.y + padding};
        const ImVec2 canvas{scale * float(size.x) + 2 * padding,
                            scale * float(size.y) + 2 * padding};
        auto* draw = ImGui::GetWindowDrawList();
        std::optional<glm::vec2> anchor;
        if (editing) {
            draw->PushClipRect(top, {top.x + canvas.x, top.y + canvas.y}, true);
            auto pivot = info.outfit ? doll.pivot : source.pivot;
            if (mirror) pivot.x = size.x - 1 - pivot.x;
            anchor =
                effectAnchor(source, effects->sequence.preset().attachment, mirroredBody, pivot);
            if (anchor) {
                *anchor = glm::vec2{origin.x, origin.y} + *anchor * scale;
                effects->paint(*anchor, scale, true);
            }
        }
        for (int y = 0; y < size.y; y += stride) {
            for (int x = 0; x < size.x; x += stride) {
                const int u = mirror ? size.x - 1 - x : x;
                const auto pixel = image.at(pos.x + u, pos.y + y);
                if (!pixel.a) continue;
                draw->AddRectFilled({origin.x + scale * float(x), origin.y + scale * float(y)},
                                    {origin.x + scale * float(std::min(x + stride, size.x)),
                                     origin.y + scale * float(std::min(y + stride, size.y))},
                                    IM_COL32(pixel.r, pixel.g, pixel.b, pixel.a));
            }
        }
        if (editing) {
            if (anchor) effects->paint(*anchor, scale, false);
            draw->PopClipRect();
        }
        ImGui::Dummy(canvas);
    }
    for (const auto& point : frames) {
        ImGui::Text("%s %lld ms   #%d   +%d ms", &point == &selected ? ">" : " ",
                    static_cast<long long>(point.startMs), point.frame, point.durationMs);
        for (const auto& event : point.events) ImGui::BulletText("%s", event.c_str());
    }
}

} // namespace obskur::editor
