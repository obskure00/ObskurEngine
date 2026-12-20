#include "editor/quest_panel.hpp"

#include "editor/record_panel.hpp"
#include "sim/data/strings.hpp"
#include <format>
#include <imgui.h>
#include <imgui_stdlib.h>

namespace obskur::editor {
void QuestPanel::invalidate() {
    flow = {};
    knots.clear();
    preview.clear();
    message.clear();
}

void QuestPanel::draw(data::RecordDb& db, RecordPanel& panel, const assets::Vfs& files) {
    ImGui::BeginChild("##quest-flow");
    auto edit = [&](const std::string& kind, const std::string& id) {
        panel.type = kind;
        panel.record = id;
        panel.filter.clear();
        panel.preview.reset();
        panel.message.clear();
        openForm = true;
    };
    auto select = [&](const char* label, const char* kind, std::string& value) {
        if (value.empty() && panel.type == kind) value = panel.record;
        bool changed = false;
        ImGui::SetNextItemWidth(160);
        if (ImGui::BeginCombo(label, value.empty() ? "Pick a record" : value.c_str())) {
            for (auto& row : db.list(kind))
                if (ImGui::Selectable(row.id.c_str(), row.id == value)) {
                    value = row.id;
                    changed = true;
                }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::PushID(kind);
        if (ImGui::Button("Edit form")) edit(kind, value);
        ImGui::PopID();
        return changed;
    };
    if (select("Quest", "QuestDef", quest)) invalidate();
    if (ImGui::Button("Trace stages and check knots")) {
        flow = {};
        knots.clear();
        auto records = db.snapshot();
        if (records) {
            if (!quest.empty()) flow = inspectQuest(*records, quest);
            knots = checkKnots(*records, files);
            message = std::format("{} stage(s), {} issue(s)", flow.stages.size(),
                                  flow.issues.size() + knots.size());
        } else {
            const auto& issues = db.validate();
            message = issues.empty() ? "Recheck records" : issues.front().text();
        }
    }
    if (!message.empty()) ImGui::TextWrapped("%s", message.c_str());
    int row = 0;
    for (const auto* group : {&flow.issues, &knots})
        for (const auto& issue : *group) {
            ImGui::PushID(row++);
            if (ImGui::SmallButton("Inspect")) edit(issue.type, issue.id);
            ImGui::SameLine();
            ImGui::TextWrapped("%s  %s", issue.id.c_str(), issue.message.c_str());
            ImGui::PopID();
        }
    if (!flow.description.empty()) ImGui::TextWrapped("%s", flow.description.c_str());
    if (!flow.stages.empty()) ImGui::SeparatorText("Stage routes");
    for (const auto& node : flow.stages) {
        ImGui::PushID(row++);
        ImGui::Separator();
        if (ImGui::SmallButton("Edit stage")) edit("QuestStageDef", flow.id + "." + node.name);
        ImGui::SameLine();
        ImGui::Text("%s%s  ->  %s", node.reachable ? "" : "[unreachable] ", node.name.c_str(),
                    node.next.c_str());
        if (&node == &flow.stages.front()) ImGui::TextDisabled("Start");
        for (const auto& before : node.incoming) ImGui::TextDisabled("After %s", before.c_str());
        if (!node.description.empty()) ImGui::TextWrapped("%s", node.description.c_str());
        if (node.objectives.empty())
            ImGui::TextDisabled("Wait for advance");
        else
            ImGui::TextDisabled("%s", node.any ? "Any objective" : "All objectives");
        for (const auto& objective : node.objectives) ImGui::BulletText("%s", objective.c_str());
        if (!node.requirements.empty())
            ImGui::TextWrapped("Conditions  %s", node.requirements.c_str());
        if (!node.rewards.empty()) ImGui::TextWrapped("Stage reward  %s", node.rewards.c_str());
        ImGui::PopID();
    }
    if (!flow.rewards.empty()) ImGui::TextWrapped("On completion  %s", flow.rewards.c_str());

    ImGui::SeparatorText("Dialogue preview");
    if (select("NPC", "NpcDef", sample.npc)) {
        sample.knot.clear();
        preview.clear();
    }
    if (!sample.npc.empty()) {
        auto path = db.value("NpcDef", sample.npc, "story");
        if (path) ImGui::TextDisabled("%s", path->text.c_str());
    }
    if (ImGui::InputTextWithHint("Knot", "NPC default", &sample.knot)) preview.clear();
    if (ImGui::BeginCombo("Locale", sample.locale.empty() ? "Default" : sample.locale.c_str())) {
        if (ImGui::IsWindowAppearing()) {
            data::Strings strings;
            strings.load(files);
            locales = strings.locales();
        }
        if (ImGui::Selectable("Default", sample.locale.empty())) {
            sample.locale.clear();
            preview.clear();
        }
        for (const auto& locale : locales)
            if (ImGui::Selectable(locale.c_str(), sample.locale == locale)) {
                sample.locale = locale;
                preview.clear();
            }
        ImGui::EndCombo();
    }
    ImGui::TextDisabled("Sample world (JSON)");
    if (ImGui::InputTextMultiline("##world", &sample.world, {-1, 60})) preview.clear();
    if (ImGui::Button("Start / restart")) preview.start(db, files, sample);
    ImGui::SameLine();
    if (ImGui::Button("Clear run")) preview.clear();
    const auto& view = preview.view();
    if (!view.error.empty()) ImGui::TextWrapped("%s", view.error.c_str());
    for (const auto& line : view.transcript) ImGui::TextWrapped("%s", line.c_str());
    for (std::size_t i = 0; i < view.choices.size(); ++i) {
        ImGui::PushID(row++);
        bool choose = ImGui::Button("Choose");
        ImGui::SameLine();
        ImGui::TextWrapped("%s", view.choices[i].c_str());
        ImGui::PopID();
        if (choose) {
            preview.choose(i);
            break;
        }
    }
    if (!view.values.empty()) {
        if (view.choices.empty() && view.error.empty()) ImGui::TextDisabled("End of story");
        if (ImGui::TreeNode("Choice history")) {
            for (const auto& line : view.history) ImGui::BulletText("%s", line.c_str());
            ImGui::TreePop();
        }
        if (ImGui::TreeNode("Preview state")) {
            ImGui::TextUnformatted(view.values.c_str());
            for (const auto& line : view.effects) ImGui::BulletText("%s", line.c_str());
            ImGui::TreePop();
        }
    }
    ImGui::EndChild();
}
} // namespace obskur::editor
