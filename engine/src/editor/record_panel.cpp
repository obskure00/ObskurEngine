#include "editor/record_panel.hpp"
#include <format>
#include <imgui.h>
#include <sstream>

namespace obskur::editor {
namespace {
// A rename only substitutes IDs. Pretty-printed document lines stay aligned.
void drawChangedLines(const data::RecordDb::Change& change) {
    std::istringstream before(change.before), after(change.after);
    std::string oldLine, newLine;
    int line = 0;
    while (std::getline(before, oldLine) && std::getline(after, newLine)) {
        ++line;
        if (oldLine == newLine) continue;
        ImGui::TextColored({1, 0.65f, 0.55f, 1}, "%d - %s", line, oldLine.c_str());
        ImGui::TextColored({0.55f, 1, 0.65f, 1}, "%d + %s", line, newLine.c_str());
    }
}
} // namespace

bool RecordPanel::drawValidation(const data::RecordDb& db) {
    const auto& issues = db.issues();
    if (issues.empty()) return false;
    bool focus = false;
    const auto heading = std::format("Validation ({})###dbissues", issues.size());
    if (ImGui::CollapsingHeader(heading.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::BeginChild("##issues", {0, ImGui::GetTextLineHeightWithSpacing() * 4},
                              ImGuiChildFlags_Borders)) {
            int row = 0;
            for (const auto& issue : issues) {
                ImGui::PushID(row++);
                if (auto target = db.issueTarget(issue)) {
                    if (ImGui::SmallButton("Open form")) {
                        type = target->type;
                        record = target->id;
                        filter.clear();
                        newId.clear();
                        message.clear();
                        preview.reset();
                        focus = true;
                    }
                    ImGui::SameLine();
                }
                ImGui::TextWrapped("%s", issue.text().c_str());
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
    }
    return focus;
}

bool RecordPanel::drawRelationships(data::RecordDb* db) {
    bool edited = false;
    std::string error;
    const auto note = [&](bool ok, const std::string& reason) {
        message = ok ? std::string() : reason;
        edited = edited || ok;
    };
    ImGui::BeginChild("##dbrelations", {0, 0}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_HorizontalScrollbar);
    if (ImGui::Button("Reopen from disk")) ImGui::OpenPopup("Reopen database?");
    if (ImGui::BeginPopupModal("Reopen database?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("This discards all unsaved record edits and the pending rename.");
        if (ImGui::Button("Discard edits and reopen")) {
            db->open();
            record.clear();
            message.clear();
            preview.reset();
            edited = true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (auto* last = db->lastRename()) {
        if (ImGui::Button("Undo rename")) {
            const auto oldId = last->from;
            const auto oldType = last->type;
            const bool ok = db->undoRename(&error);
            note(ok, error);
            if (ok) {
                record = oldId;
                type = oldType;
                preview.reset();
            }
        }
    }
    if (!db->contains(type, record)) {
        ImGui::TextDisabled("Select a record under Table or Form.");
    } else {
        ImGui::Text("%s / %s", type.c_str(), record.c_str());
        if (ImGui::Button("Preview rename")) {
            preview = db->previewRename(type, record, newId, &error);
            message = error;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("Use the new id box above.");
        if (preview) {
            const auto& plan = *preview;
            for (const auto& change : plan.changes) {
                if (ImGui::TreeNode(change.file.c_str())) {
                    drawChangedLines(change);
                    if (ImGui::TreeNode("Full documents")) {
                        ImGui::TextDisabled("Before");
                        ImGui::TextUnformatted(change.before.c_str());
                        ImGui::Separator();
                        ImGui::TextDisabled("After");
                        ImGui::TextUnformatted(change.after.c_str());
                        ImGui::TreePop();
                    }
                    ImGui::TreePop();
                }
            }
            ImGui::TextWrapped("Review dynamic Lua and Ink references manually. Scripts, "
                               "maps, prefabs and saved games are unchanged.");
            if (!plan.manual.empty() && ImGui::TreeNode("Script files to review")) {
                for (auto& path : plan.manual) ImGui::TextUnformatted(path.c_str());
                ImGui::TreePop();
            }
            if (ImGui::Button("Apply to open documents")) {
                const bool ok = db->applyRename(plan, &error);
                note(ok, error);
                if (ok) record = plan.to;
                preview.reset();
            } else {
                ImGui::SameLine();
                if (ImGui::Button("Discard preview")) preview.reset();
            }
        }
        const auto links = db->links();
        ImGui::SeparatorText("Used by");
        int row = 0;
        for (auto& link : links) {
            if (link.targetType != type || link.target != record) continue;
            ImGui::PushID(row++);
            const auto label = std::format("{} / {} / {}", link.type, link.id, link.field);
            bool follow = ImGui::Selectable(label.c_str());
            ImGui::PopID();
            if (follow) {
                type = link.type;
                record = link.id;
                preview.reset();
                break;
            }
        }
        ImGui::SeparatorText("References defined here");
        for (auto& link : links) {
            if (link.type != type || link.id != record) continue;
            ImGui::PushID(row++);
            auto label = std::format("{} ({})", link.field, link.targetType);
            if (ImGui::BeginCombo(label.c_str(), link.target.c_str())) {
                for (auto& target : db->list(link.targetType)) {
                    if (ImGui::Selectable(target.id.c_str(), target.id == link.target)) {
                        note(db->retarget(link, target.id, &error), error);
                        preview.reset();
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    return edited;
}
} // namespace obskur::editor
