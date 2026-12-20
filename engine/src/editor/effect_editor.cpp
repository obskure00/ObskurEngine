#include "editor/effect_editor.hpp"

#include <glm/common.hpp>
#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace obskur::editor {

std::optional<glm::vec2> effectAnchor(const anim::Frame& frame, std::string_view attachment,
                                      bool mirrored, glm::ivec2 previewPivot) {
    if (attachment.empty()) return glm::vec2(previewPivot);
    for (const auto& slice : frame.slices) {
        if (!attachment.starts_with("attach:") || attachment != slice.name) continue;
        if (slice.pivot.x < 0 || slice.pivot.y < 0 || slice.pivot.x >= frame.size.x ||
            slice.pivot.y >= frame.size.y)
            return std::nullopt;
        auto delta = glm::vec2(slice.pivot) - glm::vec2(frame.pivot);
        if (mirrored) delta.x = -delta.x;
        return glm::vec2(previewPivot) + delta;
    }
    return std::nullopt;
}

void EffectEditor::hide() {
    sequence.pause();
    elapsed = 0;
    visible = false;
}

void EffectEditor::controls(const anim::Frame& source, std::string_view prefs) {
    visible = ImGui::CollapsingHeader("Combat effects");
    if (!visible) {
        hide();
        return;
    }
    const auto id = ImGui::GetID("effectOwner");
    if (owner != id) {
        sequence.skip();
        elapsed = 0;
        owner = id;
    }
    auto p = sequence.preset();
    int kind = static_cast<int>(p.kind);
    ImGui::Combo("Effect", &kind, "Weapon trail\0Impact\0Casting\0Decal\0Death\0");
    p.kind = static_cast<rpg::EffectKind>(kind);
    if (ImGui::BeginCombo("Attachment", p.attachment.empty() ? "Pivot" : p.attachment.c_str())) {
        if (ImGui::Selectable("Pivot", p.attachment.empty())) p.attachment.clear();
        for (const auto& slice : source.slices) {
            if (!slice.name.starts_with("attach:")) continue;
            if (ImGui::Selectable(slice.name.c_str(), p.attachment == slice.name))
                p.attachment = slice.name;
        }
        ImGui::EndCombo();
    }
    ImGui::Combo("Direction", &p.direction, "E\0SE\0S\0SW\0W\0NW\0N\0NE\0");
    ImGui::SliderInt("Length (ticks)", &p.ticks, 6, 120, "%d", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderInt("Reach (px)", &p.reach, 1, 48, "%d", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderInt("Particles", &p.count, 4, 32, "%d", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderInt("Emitter cap", &p.cap, 1, 8, "%d", ImGuiSliderFlags_AlwaysClamp);
    float color[] = {float(p.rgb >> 16) / 255, float((p.rgb >> 8) & 255) / 255,
                     float(p.rgb & 255) / 255};
    if (ImGui::ColorEdit3("Tint", color)) {
        const auto byte = [](float f) { return int(std::round(std::clamp(f, 0.f, 1.f) * 255)); };
        p.rgb = (byte(color[0]) << 16) | (byte(color[1]) << 8) | byte(color[2]);
    }
    if (p != sequence.preset()) {
        const int position =
            sequence.pixels().empty() ? p.ticks / 2 : std::min(sequence.cursor(), p.ticks - 1);
        if (sequence.configure(p))
            sequence.seek(position);
        else
            message = "Invalid effect or attachment";
        elapsed = 0;
    }
    // Only advance the editor clock. Losing the selected socket pauses the effect.
    preview = effectAnchor(source, sequence.preset().attachment, false, {}).has_value();
    if (!preview) {
        sequence.pause();
        ImGui::TextDisabled("Attachment missing on this frame");
    }
    if (sequence.emitters()) {
        elapsed += std::clamp(ImGui::GetIO().DeltaTime, 0.f, 2.f) * 60;
        const int ticks = int(elapsed);
        elapsed -= float(ticks);
        sequence.advance(ticks);
    }
    int tick = sequence.cursor();
    if (ImGui::SliderInt("Effect tick", &tick, 0, sequence.preset().ticks, "%d",
                         ImGuiSliderFlags_AlwaysClamp)) {
        sequence.seek(tick);
        elapsed = 0;
    }
    ImGui::BeginDisabled(!preview);
    if (ImGui::Button("Cast")) {
        if (!sequence.emitters()) elapsed = 0;
        message = sequence.cast() ? "" : "Emitter cap reached";
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Pause")) sequence.pause();
    ImGui::SameLine();
    if (ImGui::Button("Skip")) sequence.skip();
    ImGui::Text("Emitters %zu / %d", sequence.emitters(), sequence.preset().cap);
    ImGui::InputText("Preset", &name);
    const bool validName =
        !prefs.empty() && !name.empty() && name.size() <= 48 &&
        name.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") ==
            std::string::npos;
    const auto dir = std::filesystem::path(prefs) / "effects";
    ImGui::BeginDisabled(!validName);
    if (ImGui::Button("Save effect") && validName)
        message = rpg::saveEffect(dir / (name + ".json"), sequence.preset()) ? "Saved"
                                                                             : "Cannot save preset";
    ImGui::SameLine();
    if (ImGui::Button("Load effect") && validName) {
        const auto loaded = rpg::loadEffect(dir / (name + ".json"));
        if (loaded && sequence.configure(*loaded)) {
            sequence.seek(sequence.preset().ticks / 2);
            message = "Loaded";
        } else
            message = "Missing or invalid preset";
    }
    ImGui::EndDisabled();
    if (prefs.empty())
        ImGui::TextDisabled("No preference directory");
    else if (!validName)
        ImGui::TextDisabled("Use 1-48 letters, digits, - or _");
    else
        ImGui::TextWrapped("%s", (dir / (name + ".json")).generic_string().c_str());
    if (!message.empty()) ImGui::TextWrapped("%s", message.c_str());
}

void EffectEditor::paint(glm::vec2 anchor, float scale, bool ground) const {
    const auto& preset = sequence.preset();
    if (!visible || ground != (preset.kind == rpg::EffectKind::Decal)) return;
    auto* draw = ImGui::GetWindowDrawList();
    const int c = preset.rgb;
    for (const auto& dot : sequence.pixels()) {
        const auto xy = anchor + glm::round(dot.offset) * scale;
        draw->AddRectFilled({xy.x, xy.y}, {xy.x + scale, xy.y + scale},
                            IM_COL32(c >> 16, (c >> 8) & 255, c & 255, int(255 * dot.opacity)));
    }
}

} // namespace obskur::editor
