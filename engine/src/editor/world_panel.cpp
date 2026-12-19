#include "core/projection.hpp"
#include "editor/debug_overlay.hpp"
#include "editor/geometry.hpp"
#include "editor/preview.hpp"
#include <algorithm>
#include <cmath>
#include <format>
#include <glm/geometric.hpp>
#include <imgui.h>

namespace obskur::editor {
namespace {
constexpr auto payload = "OBSKUR_PREFAB";

bool selected(const MapSession& session, int id) {
    return std::ranges::find(session.selection(), id) != session.selection().end();
}
void hierarchy(WorldWorkspace& w) {
    auto& s = w.session;
    ImGui::SeparatorText("Hierarchy");
    for (const auto& l : s.document().root().at("layers")) {
        if (w.story(l) != w.floor || l.at("type") != "objectgroup") continue;
        const int layer = l.at("id").get<int>();
        ImGui::PushID(layer);
        if (w.kind(l) == "Entities" && ImGui::RadioButton("Drop here", layer == w.layer))
            w.layer = layer;
        if (ImGui::TreeNodeEx("layer", ImGuiTreeNodeFlags_DefaultOpen, "%s #%d", w.kind(l).c_str(),
                              layer)) {
            for (const auto& o : l.at("objects")) {
                const int id = o.at("id").get<int>();
                const auto label = std::format("#{} {}", id,
                                               o.contains("name") && o.at("name").is_string()
                                                   ? o.at("name").get<std::string>()
                                                   : w.kind(o));
                if (ImGui::Selectable(label.c_str(), selected(s, id))) s.select({id});
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (ImGui::Button("Delete selected") && !s.erase())
        w.message = "Select objects with no incoming references.";
    ImGui::SeparatorText("Linked overrides");
    if (const auto* fields = w.fields()) {
        for (const auto& [key, base] : *fields) {
            const auto* local = w.property(*s.document().object(s.selection().front()), key);
            const auto& val = local ? *local : base;
            ImGui::PushID(key.c_str());
            ImGui::TextUnformatted(key.c_str());
            ImGui::SetNextItemWidth(108);
            if (base.is_number() && val.is_number()) {
                double n = val.get<double>();
                if (ImGui::InputDouble("##value", &n, 0, 0, "%.5g",
                                       ImGuiInputTextFlags_EnterReturnsTrue))
                    w.edit(key, n);
            } else if (base.is_boolean() && val.is_boolean()) {
                bool flag = val.get<bool>();
                if (ImGui::Checkbox("##value", &flag)) w.edit(key, flag);
            } else
                ImGui::TextUnformatted("Type changed");
            if (local) {
                ImGui::SameLine();
                if (ImGui::SmallButton("Reset")) w.edit(key, nullptr);
            }
            ImGui::PopID();
        }
    }
}

void canvas(WorldWorkspace& w, const WorldView& view, const ViewportOverlayInfo& v) {
    auto avail = ImGui::GetContentRegionAvail();
    if (v.viewSize.x <= 0 || v.viewSize.y <= 0 || avail.x < 1 || avail.y < 1) return;
    const auto dims = glm::vec2(v.viewSize), offset = glm::vec2(v.viewPos),
               tex = glm::vec2(v.textureSize);
    const float scale = std::min(avail.x / dims.x, avail.y / dims.y);
    const auto at = ImGui::GetCursorScreenPos();
    const ImVec2 end{at.x + dims.x * scale, at.y + dims.y * scale};
    const auto screen = [&](glm::vec2 p) {
        auto d = (p - offset) * scale;
        return ImVec2(at.x + d.x, at.y + d.y);
    };
    const auto m = ImGui::GetMousePos();
    const auto p = offset + glm::vec2(m.x - at.x, m.y - at.y) / scale;
    const auto xy = view.position(p, w.elevation, w.grid);
    auto* draw = ImGui::GetWindowDrawList();
    ImGui::InvisibleButton("Map", {dims.x * scale, dims.y * scale});
    draw->PushClipRect(at, end, true);
    if (view.terrain && view.terrain->floorCount() > 1)
        draw->AddRectFilled(at, end, IM_COL32(19, 24, 33, 255));
    else
        draw->AddImage(static_cast<ImTextureID>(v.texture), at, end,
                       {offset.x / tex.x, 1 - offset.y / tex.y},
                       {(offset.x + dims.x) / tex.x, 1 - (offset.y + dims.y) / tex.y});
    if (ImGui::BeginDragDropTarget()) {
        if (const auto* data = ImGui::AcceptDragDropPayload(payload)) {
            if (!w.place(static_cast<const char*>(data->Data), xy))
                w.message = "Choose an Entities layer on this floor.";
            else
                w.message = "Placed. Save and reload to see the sprite.";
        }
        ImGui::EndDragDropTarget();
    }
    if (ImGui::IsItemClicked()) w.start = p;
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) w.cursor = xy;
    if (w.start) {
        const auto a = screen(*w.start);
        if (ImGui::IsMouseReleased(0)) {
            if (ImGui::IsMouseDragging(0) || glm::length(p - *w.start) * scale > 4.f)
                w.marquee(view, *w.start, p);
            else if (view.terrain->floorCount() > 1)
                w.marquee(view, p - 5.f / scale, p + 5.f / scale);
            else if (ImGui::IsItemHovered())
                w.selectVisible(view, glm::ivec2(glm::floor(p)));
            w.start.reset();
        } else if (ImGui::IsMouseDown(0))
            draw->AddRect({std::min(a.x, m.x), std::min(a.y, m.y)},
                          {std::max(a.x, m.x), std::max(a.y, m.y)}, IM_COL32(255, 230, 136, 255));
        else
            w.start.reset();
    }
    for (const auto& l : w.session.document().root().at("layers")) {
        if (w.story(l) != w.floor || l.at("type") != "objectgroup") continue;
        for (const auto& o : l.at("objects")) {
            const auto pt = screen(view.pixel(o, w.floor));
            const int id = o.at("id").get<int>();
            const bool active = selected(w.session, id);
            draw->AddCircle(pt, active ? 7.f : 4.f,
                            active ? IM_COL32(255, 215, 95, 255) : IM_COL32(103, 229, 240, 255), 12,
                            2);
            if (active) draw->AddText({pt.x + 8, pt.y}, IM_COL32_WHITE, std::to_string(id).c_str());
        }
    }
    if (ImGui::IsMouseHoveringRect(at, end)) {
        const auto pos = screen(project({xy, w.elevation}) * view.density - view.origin);
        draw->AddCircleFilled(pos, 3, IM_COL32_WHITE);
        draw->AddText({at.x + 5, at.y + 5}, IM_COL32_WHITE,
                      std::format("x {:.1f} y {:.1f}", xy.x, xy.y).c_str());
    }
    draw->PopClipRect();
}

void panel(const OverlayFrame& frame, std::shared_ptr<WorldWorkspace>& state) {
    const auto& view = frame.world;
    if (!state && view.path.empty()) {
        ImGui::TextUnformatted("Load a Tiled map first.");
        return;
    }
    if (!state) state = std::make_shared<WorldWorkspace>(view);
    auto& w = *state;
    auto& s = w.session;
    ImGui::TextUnformatted(s.title().c_str());
    ImGui::SameLine();
    if (ImGui::Button("Reopen") && !(w.preview && w.preview->running()))
        ImGui::OpenPopup("Reopen map?");
    if (ImGui::BeginPopupModal("Reopen map?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("Discard edits and open the current runtime map?");
        if (ImGui::Button("Discard")) {
            state.reset();
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return;
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (!s.document().editable()) {
        ImGui::TextUnformatted(s.document().problem().c_str());
        return;
    }
    if (w.preview && w.preview->running()) {
        previewControls(w, view);
        return;
    }
    if (ImGui::Button("Undo") && s.undo()) s.select({});
    ImGui::SameLine();
    if (ImGui::Button("Redo") && s.redo()) s.select({});
    ImGui::SameLine();
    if (ImGui::Button("Save")) {
        auto result = w.project.empty() ? MapSave::Invalid : s.save(w.project);
        w.message = result == MapSave::Saved       ? "Saved"
                    : result == MapSave::Unchanged ? "No changes"
                    : result == MapSave::Conflict
                        ? "Source changed. Save blocked."
                        : "Save blocked. Check permissions and pending recovery.";
    }
    ImGui::SameLine();
    ImGui::TextUnformatted(w.message.c_str());
    if (s.document().path() != view.path) {
        ImGui::TextUnformatted("Map changed. Save edits or reopen.");
        return;
    }
    previewControls(w, view);
    int index = w.floor;
    ImGui::SetNextItemWidth(96);
    if (ImGui::InputInt("Floor", &index, 0, 0))
        w.isolate(std::clamp(index, 0, view.terrain->floorCount() - 1));
    ImGui::SameLine();
    bool geometry = bool(w.geometry);
    if (ImGui::Checkbox("Geometry", &geometry)) {
        w.start.reset();
        if (geometry)
            w.geometry = std::make_shared<Geometry>();
        else
            w.geometry.reset();
    }
    if (w.geometry) {
        geometryPanel(w, view);
        return;
    }
    ImGui::SameLine();
    ImGui::Checkbox("Grid (16)", &w.grid);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(100);
    if (ImGui::InputFloat("Drop plane Z", &w.elevation, 1, 16, "%.1f") &&
        !std::isfinite(w.elevation))
        w.elevation = 0;
    ImGui::TextUnformatted("Drag a prefab onto the map. Drag across pins to select.");
    if (ImGui::BeginChild("Browser", {215, 0}, ImGuiChildFlags_Borders)) {
        if (ImGui::Button("Refresh prefabs")) w.refresh(view);
        for (const auto& entry : w.browser) {
            const auto& name = entry.first;
            ImGui::Selectable(name.c_str());
            if (ImGui::BeginDragDropSource()) {
                ImGui::SetDragDropPayload(payload, name.c_str(), name.size() + 1);
                ImGui::TextUnformatted(name.c_str());
                ImGui::EndDragDropSource();
            }
        }
        hierarchy(w);
    }
    ImGui::EndChild();
    ImGui::SameLine();
    if (ImGui::BeginChild("Canvas")) {
        canvas(w, view, frame.viewport);
    }
    ImGui::EndChild();
}
} // namespace
void drawWorld(const OverlayFrame& frame, std::shared_ptr<WorldWorkspace>& workspace, bool& open) {
    ImGui::SetNextWindowSize({860, 550}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("World", &open)) panel(frame, workspace);
    ImGui::End();
}
} // namespace obskur::editor
