#include "editor/hud_panel.hpp"
#include "editor/debug_overlay.hpp"
#include "render/ui_renderer.hpp"
#include "ui/hud_content.hpp"

#include <glm/common.hpp>
#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>

namespace obskur::editor {
namespace {
using Layout = ui::HudLayout;

std::filesystem::path projectRoot(const OverlayFrame& frame) {
    if (!frame.world.files) return {};
    const auto& mounts = frame.world.files->mounts();
    for (auto it = mounts.rbegin(); it != mounts.rend(); ++it) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(*it / "game.json", ec)) return *it;
    }
    return {};
}

void message(HudEditor& e, MapSave result) {
    switch (result) {
    case MapSave::Saved:
        e.message = "Saved hud.json";
        break;
    case MapSave::Conflict:
        e.message = "Disk changed. Local copy kept in hud.json.obskur-pending.";
        break;
    case MapSave::RecoveryPending:
        e.message = "Pending edit. Recover from a clean layout, then Publish.";
        break;
    case MapSave::Unchanged:
        e.message = "No changes";
        break;
    case MapSave::IoError:
        e.message = "Write failed. Inspect hud.json.obskur-pending.";
        break;
    default:
        e.message = "Cannot publish. Check the original and pending files.";
        break;
    }
}

void tools(HudEditor& e) {
    auto& session = e.session;
    if (ImGui::Button("Example")) {
        e.change(exampleHud());
        e.selected = 0;
    }
    ImGui::SameLine();
    if (ImGui::Button("Undo") && session.undo()) e.message = "Undone";
    ImGui::SameLine();
    if (ImGui::Button("Redo") && session.redo()) e.message = "Redone";
    ImGui::SameLine();
    if (ImGui::Button("Save")) message(e, session.save());
    ImGui::SameLine();
    ImGui::BeginDisabled(session.dirty());
    if (ImGui::Button("Recover"))
        e.message = session.recover() ? "Recovered. Publish to finish." : "No matching recovery";
    ImGui::SameLine();
    if (ImGui::Button("Reopen")) {
        session = HudSession(session.project());
        e.selected = -1;
        e.message.clear();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Publish")) message(e, session.publish());
    ImGui::SameLine();
    ImGui::TextDisabled("hud.json%s", session.dirty() ? " *" : "");
    if (e.selected >= int(session.layout().nodes.size())) e.selected = -1;
}

void paint(const ui::DrawList& list, const render::UiRenderer* renderer, ImVec2 origin,
           float zoom) {
    auto* out = ImGui::GetWindowDrawList();
    for (const auto& q : list.quads()) {
        const auto c = q.colour;
        const auto colour = IM_COL32(c.r, c.g, c.b, c.a);
        const ImVec2 p{origin.x + float(q.dst.x) * zoom, origin.y + float(q.dst.y) * zoom};
        const ImVec2 end{p.x + float(q.dst.z) * zoom, p.y + float(q.dst.w) * zoom};
        if (q.texture == ui::kWhiteTexture) {
            out->AddRectFilled(p, end, colour);
        } else if (renderer) {
            const auto tex = renderer->textureHandle(q.texture);
            const glm::vec2 size(renderer->textureSize(q.texture));
            if (!tex || size.x <= 0 || size.y <= 0) continue;
            const auto uv = glm::vec2(q.src) / size;
            const auto farUV = uv + glm::vec2(q.src.z, q.src.w) / size;
            out->AddImage(static_cast<ImTextureID>(tex), p, end, {uv.x, uv.y}, {farUV.x, farUV.y},
                          colour);
        }
    }
}

void canvas(HudEditor& e, const OverlayFrame& frame) {
    const auto view = e.viewport == 0   ? glm::ivec2{320, 180}
                      : e.viewport == 1 ? glm::ivec2{240, 135}
                                        : glm::ivec2{640, 360};
    const auto avail = ImGui::GetContentRegionAvail();
    e.zoom = std::max(0.25f, std::min(avail.x / float(view.x), avail.y / float(view.y)));
    if (e.zoom >= 1) e.zoom = std::floor(e.zoom);
    const auto origin = ImGui::GetCursorScreenPos();
    e.origin = {origin.x, origin.y};
    const ImVec2 size{float(view.x) * e.zoom, float(view.y) * e.zoom};
    const ImVec2 end{origin.x + size.x, origin.y + size.y};
    ImGui::InvisibleButton("##canvas", size);
    auto layout = e.session.layout();
    const ui::Rect safe{.size = view};
    auto boxes = ui::arrangeHud(layout, safe);
    if (ImGui::IsItemActivated()) {
        const auto p = ImGui::GetMousePos();
        const glm::ivec2 point{int((p.x - origin.x) / e.zoom), int((p.y - origin.y) / e.zoom)};
        e.selected = -1;
        for (std::size_t i = 0; i < boxes.size(); ++i)
            if (boxes[i].contains(point)) e.selected = int(i);
        e.dragging = e.selected >= 0;
        e.delta = {};
    }
    if (e.dragging && e.selected >= 0 && e.selected < int(layout.nodes.size())) {
        if (ImGui::IsItemActive()) {
            const auto d = ImGui::GetMouseDragDelta(0, 0);
            e.delta = glm::ivec2(glm::round(glm::vec2{d.x, d.y} / e.zoom));
        }
        auto& offset = layout.nodes[std::size_t(e.selected)].offset;
        offset = glm::clamp(offset + e.delta, glm::ivec2(-4096), glm::ivec2(4096));
        boxes = ui::arrangeHud(layout, safe);
        if (!ImGui::IsItemActive()) {
            if (ImGui::IsItemDeactivated()) e.change(layout);
            e.dragging = false;
        }
    }
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect(origin, end, true);
    draw->AddRectFilled(origin, end, IM_COL32(18, 23, 33, 255));
    for (int x = 0; x < view.x; x += 16)
        for (int y = 0; y < view.y; y += 16)
            draw->AddRectFilled(
                {origin.x + float(x) * e.zoom, origin.y + float(y) * e.zoom},
                {origin.x + float(x) * e.zoom + 1, origin.y + float(y) * e.zoom + 1},
                IM_COL32(91, 106, 120, 255));
    const ui::Theme fallback;
    const auto& theme = frame.hudTheme ? *frame.hudTheme : fallback;
    ui::DrawList list;
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        const auto& node = layout.nodes[i];
        ui::drawHudContent(list, theme, layout.components[std::size_t(node.component)], boxes[i],
                           layout.palette, ui::HudState(e.preview),
                           ui::previewHud(node, theme, ui::HudPreview(e.data)));
    }
    paint(list, frame.uiRenderer, origin, e.zoom);
    if (e.selected >= 0 && e.selected < int(boxes.size())) {
        const auto box = boxes[std::size_t(e.selected)];
        draw->AddRect(
            {origin.x + float(box.pos.x) * e.zoom - 1, origin.y + float(box.pos.y) * e.zoom - 1},
            {origin.x + float(box.right()) * e.zoom + 1,
             origin.y + float(box.bottom()) * e.zoom + 1},
            IM_COL32(104, 224, 205, 255));
    }
    draw->PopClipRect();
}

std::string nextName(std::string prefix, const auto& entries) {
    for (int i = 1;; ++i) {
        auto name = prefix + std::to_string(i);
        if (std::ranges::none_of(entries, [&](const auto& v) { return v.name == name; }))
            return name;
    }
}
void field(const char* label, glm::ivec2& value) {
    int xy[] = {value.x, value.y};
    if (ImGui::InputInt2(label, xy)) value = {xy[0], xy[1]};
}
void styleKey(const char* label, std::string& value, const auto& options, bool optional) {
    if (ImGui::BeginCombo(label, value.c_str())) {
        if (optional && ImGui::Selectable("none", value == "none")) value = "none";
        for (const auto& [name, unused] : options)
            if (ImGui::Selectable(name.c_str(), name == value)) value = name;
        ImGui::EndCombo();
    }
}
void properties(HudEditor& e, const ui::Theme* theme) {
    auto next = e.session.layout();
    auto& nodes = next.nodes;
    auto& styles = next.components;
    ImGui::SeparatorText("Hierarchy");
    if (ImGui::Button("Add")) {
        if (styles.empty()) styles.push_back({.name = "Panel"});
        nodes.push_back(
            {.name = nextName("item", nodes), .anchor = ui::Anchor::Centre, .label = "Item"});
        e.change(std::move(next));
        e.selected = int(e.session.layout().nodes.size()) - 1;
        return;
    }
    ImGui::SameLine();
    if (ImGui::Button("Duplicate") && e.selected >= 0) {
        auto copy = nodes[std::size_t(e.selected)];
        copy.name = nextName("item", nodes);
        if (copy.parent < 0 ||
            styles[std::size_t(nodes[std::size_t(copy.parent)].component)].flow ==
                ui::HudFlow::Free)
            copy.offset += glm::ivec2{4, 4};
        nodes.push_back(copy);
        e.change(std::move(next));
        e.selected = int(e.session.layout().nodes.size()) - 1;
        return;
    }
    ImGui::SameLine();
    if (ImGui::Button("Remove") && e.selected >= 0) {
        if (e.session.removeNode(e.selected)) {
            e.selected = -1;
            e.message.clear();
        } else
            e.message = "Move or remove child nodes first";
        return;
    }
    if (ImGui::BeginListBox("##nodes", {-1, 94})) {
        for (int i = 0; i < int(nodes.size()); ++i) {
            const auto& n = nodes[std::size_t(i)];
            auto name = n.name;
            for (int p = n.parent; p >= 0; p = nodes[std::size_t(p)].parent) name = "  " + name;
            if (ImGui::Selectable(name.c_str(), i == e.selected)) e.selected = i;
        }
        ImGui::EndListBox();
    }
    if (e.selected < 0) return;
    auto& n = nodes[std::size_t(e.selected)];
    ImGui::PushID(e.selected);
    ImGui::PushItemWidth(154);
    ImGui::InputText("ID", &n.name);
    ImGui::InputText("Caption", &n.label);
    const auto automatic =
        "Auto (" + std::string(ui::hudBinding(ui::HudNode{.name = n.name, .label = {}})) + ")";
    if (ImGui::BeginCombo("Binding", n.binding.empty() ? automatic.c_str() : n.binding.c_str())) {
        if (ImGui::Selectable(automatic.c_str(), n.binding.empty())) n.binding.clear();
        for (const auto key : ui::kHudBindings)
            if (ImGui::Selectable(key.data(), key == n.binding)) n.binding = key;
        ImGui::EndCombo();
    }
    if (ImGui::BeginCombo("Parent",
                          n.parent < 0 ? "Canvas" : nodes[std::size_t(n.parent)].name.c_str())) {
        if (ImGui::Selectable("Canvas", n.parent < 0)) n.parent = -1;
        for (int i = 0; i < e.selected; ++i)
            if (ImGui::Selectable(nodes[std::size_t(i)].name.c_str(), i == n.parent)) n.parent = i;
        ImGui::EndCombo();
    }
    int anchor = int(n.anchor);
    ImGui::Combo(
        "Anchor", &anchor,
        "Top left\0Top\0Top right\0Left\0Centre\0Right\0Bottom left\0Bottom\0Bottom right\0");
    n.anchor = ui::Anchor(anchor);
    field("Offset", n.offset);
    ImGui::SeparatorText("Shared component");
    if (ImGui::BeginCombo("Component", styles[std::size_t(n.component)].name.c_str())) {
        for (int i = 0; i < int(styles.size()); ++i)
            if (ImGui::Selectable(styles[std::size_t(i)].name.c_str(), i == n.component))
                n.component = i;
        ImGui::EndCombo();
    }
    if (ImGui::Button("Make unique") && styles.size() < 32) {
        auto copy = styles[std::size_t(n.component)];
        copy.name = nextName("style", styles);
        n.component = int(styles.size());
        styles.push_back(copy);
    }
    auto& c = styles[std::size_t(n.component)];
    ImGui::InputText("Name", &c.name);
    field("Size", c.size);
    field("Min", c.minimum);
    field("Max", c.maximum);
    int flow = int(c.flow);
    ImGui::Combo("Children", &flow, "Free\0Row\0Column\0");
    c.flow = ui::HudFlow(flow);
    ImGui::SliderInt("Padding", &c.padding, 0, 64);
    ImGui::SliderInt("Gap", &c.gap, 0, 64);
    if (theme) {
        styleKey("9-slice", c.frame, theme->slices, true);
        styleKey("Text", c.colour, theme->colours, false);
    }
    ImGui::PopItemWidth();
    ImGui::PopID();
    e.change(std::move(next));
}
} // namespace

void HudEditor::change(ui::HudLayout next) {
    if (next == session.layout()) return;
    message = session.replace(std::move(next)) ? "" : "Invalid name, size or layout limit";
}

void drawHudEditor(const OverlayFrame& frame, std::shared_ptr<HudEditor>& state, bool& open) {
    ImGui::SetNextWindowSize({960, 590}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("HUD layout", &open)) {
        const auto project = projectRoot(frame);
        if (!state || (!state->session.dirty() && state->session.project() != project))
            state = std::make_shared<HudEditor>(project);
        auto& e = *state;
        if (project.empty() || e.session.project() != project) {
            ImGui::TextDisabled("Open the original game project to edit hud.json.");
        } else if (!e.session.editable()) {
            ImGui::TextDisabled("Invalid or unsupported hud.json. Edits are disabled.");
            if (ImGui::Button("Retry")) state.reset();
        } else {
            tools(e);
            auto next = e.session.layout();
            int palette = int(next.palette);
            ImGui::SetNextItemWidth(118);
            if (ImGui::Combo("Theme", &palette, "Project\0Amber\0Frost\0")) {
                next.palette = Layout::Palette(palette);
                e.change(std::move(next));
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(118);
            ImGui::Combo("State", &e.preview, "Normal\0Focused\0Disabled\0");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(118);
            ImGui::Combo("View", &e.viewport,
                         "320 x 180\0"
                         "240 x 135\0"
                         "640 x 360\0");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(130);
            ImGui::Combo("Data", &e.data, "Captions\0Empty\0Full\0Long text\0Missing icon\0");
            ImGui::TextUnformatted(e.message.empty()
                                       ? "Drag to position. Duplicates share their component."
                                       : e.message.c_str());
            if (ImGui::BeginChild("Properties", {270, 0})) properties(e, frame.hudTheme);
            ImGui::EndChild();
            ImGui::SameLine();
            if (ImGui::BeginChild("Preview", {}, ImGuiChildFlags_Borders)) canvas(e, frame);
            ImGui::EndChild();
        }
    }
    ImGui::End();
}
} // namespace obskur::editor
