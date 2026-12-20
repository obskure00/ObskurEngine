#include "editor/actor_panel.hpp"

#include "editor/animation_timeline.hpp"
#include "editor/debug_overlay.hpp"
#include "sim/anim/animator.hpp"
#include "sim/anim/sprite_sheet.hpp"
#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace obskur::editor {
namespace {
void drawMark(const ActorTrial& result) {
    ImGui::TextDisabled("First warning   /   caster +   target x");
    const auto at = ImGui::GetCursorScreenPos();
    const float width = std::max(80.f, ImGui::GetContentRegionAvail().x);
    const float radius = result.area ? result.radius : result.projectileRadius;
    const auto extent =
        std::max({float(result.setup.distance), std::abs(result.offset) + radius, 24.f});
    const float scale = std::min((width - 20) / (2 * extent), 48 / std::max(1.f, radius));
    const auto center = ImVec2(at.x + width * 0.5f, at.y + 55);
    const float x = center.x, y = center.y, end = x + float(result.setup.distance) * scale;
    auto* pen = ImGui::GetWindowDrawList();
    const auto ink = ImGui::GetColorU32(ImGuiCol_Text);
    const auto cue = ImGui::GetColorU32(ImGuiCol_PlotHistogram);
    pen->AddRectFilled(at, {at.x + width, at.y + 110}, ImGui::GetColorU32(ImGuiCol_FrameBg));
    if (result.area)
        pen->AddCircle({x + result.offset * scale, y}, std::max(1.f, result.radius * scale), cue,
                       40, 2);
    if (result.projectile) {
        const auto half = std::max(1.f, result.projectileRadius * scale);
        pen->AddRect({x, y - half}, {end, y + half}, cue);
    }
    pen->AddLine(center, {end, y}, cue);
    pen->AddLine({x - 5, y}, {x + 5, y}, ink, 2);
    pen->AddLine({x, y - 5}, {x, y + 5}, ink, 2);
    pen->AddLine({end - 4, y - 4}, {end + 4, y + 4}, ink, 2);
    pen->AddLine({end - 4, y + 4}, {end + 4, y - 4}, ink, 2);
    ImGui::Dummy({width, 110});
}

void previewClip(const ActorTrial& result, const InspectorOverlayInfo& info) {
    if (!info.animator || !info.sheet) {
        ImGui::TextDisabled("Select an animated entity for its timeline.");
        return;
    }
    auto animator = *info.animator;
    auto view = info;
    if (!result.clip.empty()) {
        const auto ref = info.sheet->findClip(result.clip, animator.direction);
        if (ref.clip < 0) {
            ImGui::Text("Selected sheet has no %s clip in this facing.", result.clip.c_str());
            return;
        }
        animator.play(result.clip);
        animator.clipIndex = ref.clip;
        animator.flip = ref.flip;
        animator.position = 0;
        view.animator = &animator;
        view.graph = nullptr;
    }
    if (!info.title.empty())
        ImGui::Text("Sheet from %.*s", int(info.title.size()), info.title.data());
    ImGui::PushID(result.ability.c_str());
    drawTimeline(view, nullptr, !result.clip.empty());
    ImGui::PopID();
}
} // namespace

void ActorPanel::draw(data::RecordDb& db, RecordPanel& panel,
                      const InspectorOverlayInfo& inspector) {
    ImGui::BeginChild("##actor-trial");
    auto edit = [&](const char* kind, const std::string& id) {
        panel.type = kind;
        panel.record = id;
        panel.filter.clear();
        panel.preview.reset();
        panel.message.clear();
        openForm = true;
    };
    auto choose = [&](const char* label, const char* kind, std::string& id, bool optional) {
        ImGui::PushID(kind);
        ImGui::SetNextItemWidth(154);
        if (ImGui::BeginCombo(label, id.empty() ? "(none)" : id.c_str())) {
            if (optional && ImGui::Selectable("(none)", id.empty())) id.clear();
            for (const auto& row : db.list(kind)) {
                if (std::string_view(kind) == "ItemDef") {
                    auto slot = db.value(kind, row.id, "slot");
                    if (!slot || slot->text.empty()) continue;
                }
                if (ImGui::Selectable(row.id.c_str(), row.id == id)) id = row.id;
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Edit form")) edit(kind, id);
        ImGui::PopID();
    };
    if (setup.enemy.empty() && panel.type == "EnemyDef") setup.enemy = panel.record;
    const auto previous = setup;
    choose("Enemy", "EnemyDef", setup.enemy, false);
    choose("Target class", "ActorClass", setup.character, true);
    choose("Target gear", "ItemDef", setup.equipment, true);
    choose("Target faction", "FactionDef", setup.faction, false);

    auto form = [&](const char* label, const char* kind, const std::string& id) {
        if (ImGui::Button(label)) edit(kind, id);
    };
    auto field = [&](const char* key) {
        auto v = db.value("EnemyDef", setup.enemy, key);
        return v ? v->text : std::string{};
    };
    form("Brain", "BrainDef", trial ? trial->brain : field("brain"));
    ImGui::SameLine();
    form("Ability", "AbilityDef", trial ? trial->ability : "");
    ImGui::SameLine();
    form("Loot", "LootTableDef", field("loot"));
    ImGui::SameLine();
    form("Damage", "DamageRulesDef", "rules");
    ImGui::TextDisabled("Create records using new id and New in the form.");
    ImGui::SliderInt("Enemy HP", &setup.health, 1, 100, "%d%%");
    ImGui::SliderInt("Distance", &setup.distance, 8, 104);
    ImGui::SliderInt("Class level", &setup.level, 1, 99);
    ImGui::InputInt("Seed", &setup.seed);
    ImGui::SliderInt("Samples", &setup.samples, 1, 10000);
    if (previous != setup) {
        error.clear();
        trial.reset();
    }
    if (ImGui::Button("Run trial")) trial = runActorTrial(db, setup, error);
    ImGui::SameLine();
    ImGui::TextDisabled("Unsaved records / isolated arena");
    if (!error.empty()) ImGui::TextWrapped("%s", error.c_str());
    if (trial) {
        const auto& t = *trial;
        ImGui::SeparatorText("Enemy decision");
        ImGui::Text("Phase %d   %s   /   %s", t.phase + 1, t.brain.c_str(), t.ability.c_str());
        std::string states;
        for (auto& state : t.transitions) {
            if (!states.empty()) states += " -> ";
            states += state;
        }
        ImGui::TextWrapped("%s", states.c_str());
        ImGui::Text("Wind-up %.2fs   active %.2fs   recovery %.2fs", t.startup, t.active,
                    t.recovery);
        drawMark(t);
        ImGui::SeparatorText("Damage per contact");
        ImGui::TextWrapped("%s", t.formula.c_str());
        ImGui::Text("ATK %.2f   DEF %.2f   power %.2f   resist %.2f", t.attack, t.defence, t.power,
                    t.resist);
        ImGui::Text("%s / %s   normal %d   critical %d", t.projectile ? "Projectile" : "Direct",
                    t.element.c_str(), t.normal, t.critical);
        ImGui::Text("Mean %.2f   observed %.2f", t.expected, t.measured);
        ImGui::Text("Critical %.2f%%   observed %.2f%%", 100 * t.chance,
                    100.0 * t.crits / t.setup.samples);
        ImGui::SeparatorText("Loot per defeat");
        if (t.drops.empty()) ImGui::TextDisabled("No eligible drops");
        for (const auto& drop : t.drops) {
            ImGui::Text("%s   %.2f%%   observed %.2f%%", drop.item.c_str(), 100 * drop.chance,
                        100.0 * drop.observed / t.setup.samples);
            ImGui::Text("Mean quantity %.3f   observed %.3f", drop.mean,
                        double(drop.units) / t.setup.samples);
        }
        ImGui::TextWrapped(
            "Samples assume one contact. Prefabs, scripts and animation events are excluded.");
        previewClip(t, inspector);
    }
    ImGui::EndChild();
}
} // namespace obskur::editor
