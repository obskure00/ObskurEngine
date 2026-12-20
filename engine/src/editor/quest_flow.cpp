#include "editor/quest_flow.hpp"
#include "rpg/dialogue/ink.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/quests/quests.hpp"
#include "sim/assets/vfs.hpp"
#include <map>
#include <set>
#include <tuple>

namespace obskur::editor {
namespace {
using Grant = std::tuple<rpg::Reward::Kind, std::string, std::int64_t>;
using Grants = std::set<Grant>;
bool terminal(std::string_view name) {
    return name == "complete" || name == "fail";
}
} // namespace

QuestFlow inspectQuest(const data::Records& records, std::string_view id) {
    QuestFlow flow;
    flow.id = id;
    auto problem = [&](const std::string& stage, std::string message) {
        if (stage.empty())
            flow.issues.push_back({"QuestDef", flow.id, std::move(message)});
        else
            flow.issues.push_back({"QuestStageDef", flow.id + "." + stage, std::move(message)});
    };
    const auto* quest = records.find<rpg::QuestDef>(id);
    if (!quest) {
        problem({}, "Missing quest");
        return flow;
    }
    flow.description = quest->description;
    flow.rewards = quest->rewards;
    const auto names = rpg::QuestTracker::stageNames(*quest);
    if (names.empty()) problem({}, "Quest has no stages");
    const auto rewards = [&](const std::string& name, const std::string& list) {
        Grants grants;
        std::vector<std::string> errors;
        for (const auto& reward : rpg::parseRewards(list, &errors)) {
            if (!grants.emplace(reward.kind, reward.target, reward.amount).second)
                problem(name, "Duplicate reward in " + list);
        }
        for (auto& error : errors) problem(name, error);
        return grants;
    };
    const auto final = rewards({}, flow.rewards);
    std::map<std::string, std::size_t, std::less<>> index;
    std::vector<Grants> grants;
    flow.stages.resize(names.size());
    for (std::size_t i = 0; i < names.size(); ++i) {
        auto& node = flow.stages[i];
        node.name = names[i];
        if (!index.emplace(node.name, i).second || terminal(node.name))
            problem({}, "Repeated or reserved stage " + node.name);
        auto* stage = records.find<rpg::QuestStageDef>(flow.id + "." + node.name);
        if (!stage) problem({}, "Missing stage " + node.name);
        if (stage) {
            node.next = stage->next;
            node.description = stage->description;
            node.rewards = stage->rewards;
            node.requirements = stage->objectives;
            node.any = stage->any;
            std::vector<std::string> errors;
            for (const auto& objective : rpg::parseObjectives(stage->objectives, &errors)) {
                node.objectives.push_back(objective.text);
            }
            for (const auto& error : errors) problem(node.name, error);
        }
        if (node.next.empty()) node.next = i + 1 < names.size() ? names[i + 1] : "complete";
        grants.push_back(rewards(node.name, node.rewards));
    }
    for (const auto& node : flow.stages) {
        if (terminal(node.next)) continue;
        auto found = index.find(node.next);
        if (found == index.end())
            problem(node.name, "Unknown next stage " + node.next);
        else
            flow.stages[found->second].incoming.push_back(node.name);
    }
    // A stage has one authored successor. Walk from the start first and
    // then inspect disconnected paths without recursion or double counting.
    std::set<std::size_t> done;
    for (std::size_t root = 0; root < names.size(); ++root) {
        if (done.contains(root)) continue;
        std::set<std::size_t> path;
        Grants paid;
        for (std::size_t at = root; !done.contains(at);) {
            auto& stage = flow.stages[at];
            if (!path.insert(at).second) {
                problem(stage.name, "Cycle through " + stage.name);
                flow.cycle = true;
                break;
            }
            stage.reachable = root == 0;
            for (const auto& grant : grants[at])
                if (!paid.insert(grant).second)
                    problem(stage.name, "Duplicate reward along this route");
            if (stage.next == "complete")
                for (const auto& grant : final)
                    if (paid.contains(grant)) problem(stage.name, "Duplicate reward on completion");
            if (terminal(stage.next) || !index.contains(stage.next)) break;
            at = index.at(stage.next);
        }
        done.insert(path.begin(), path.end());
    }
    for (const auto& stage : flow.stages)
        if (!stage.reachable) problem(stage.name, "Unreachable through record links");
    return flow;
}

std::vector<FlowIssue> checkKnots(const data::Records& records, const assets::Vfs& files) {
    std::vector<FlowIssue> issues;
    for (const auto& id : records.ids<rpg::NpcDef>()) {
        const auto& npc = *records.find<rpg::NpcDef>(id);
        if (npc.story.empty() && npc.knot.empty()) continue;
        if (!npc.story.ends_with(".ink.json")) {
            issues.push_back({"NpcDef", id, "Expected an exported .ink.json story"});
            continue;
        }
        auto json = files.readText(npc.story);
        std::string error;
        auto story = json ? rpg::InkStory::fromJson(*json, &error) : nullptr;
        if (!story)
            issues.push_back({"NpcDef", id, "Cannot read " + npc.story + " " + error});
        else if (!npc.knot.empty() && !rpg::InkRunner(story).jump(npc.knot))
            issues.push_back({"NpcDef", id, "Unknown knot " + npc.knot + " in " + npc.story});
    }
    return issues;
}
} // namespace obskur::editor
