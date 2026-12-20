#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::assets {
class Vfs;
}
namespace obskur::data {
class RecordDb;
class Records;
} // namespace obskur::data

namespace obskur::editor {
struct FlowIssue {
    std::string type, id, message;
};
struct StageNode {
    std::string name, description, next, rewards, requirements;
    std::vector<std::string> incoming, objectives;
    bool any = false, reachable = false;
};
struct QuestFlow {
    std::string id, description, rewards;
    std::vector<StageNode> stages;
    std::vector<FlowIssue> issues;
    // Includes cycles on paths entered by a script.
    bool cycle = false;
};
QuestFlow inspectQuest(const data::Records& records, std::string_view id);
std::vector<FlowIssue> checkKnots(const data::Records& records, const assets::Vfs& files);

struct StorySample {
    std::string npc, knot, locale, world = "{}";
};
struct StoryView {
    std::vector<std::string> transcript, choices, history, effects;
    std::string values, error;
};

// A run owns its records, world, player, language table and Ink variables.
// No handle to the live engine or save directory is accepted.
class StoryPreview {
public:
    StoryPreview();
    ~StoryPreview();
    void clear();
    bool start(data::RecordDb& db, const assets::Vfs& files, const StorySample& sample);
    bool choose(std::size_t index);
    const StoryView& view() const { return view_; }

private:
    struct Run;
    std::unique_ptr<Run> run_;
    StoryView view_;
    bool read();
};
} // namespace obskur::editor
