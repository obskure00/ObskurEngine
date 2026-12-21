#pragma once

// Quests (ARCHITECTURE.md §15.9, roadmap M14.3).
//
// - QuestDef records (folder "quests"): a name, a description, the stage names in order
//   ("find_key, report") and the rewards for finishing.
// - QuestStageDef records (folder "quest_stages", id "<quest>.<stage>"): what the journal says
//   at that stage, its objectives, its own rewards, and where it leads (`next`: empty for the
//   following stage, "complete", "fail" or another stage's name). A stage ends when all its
//   objectives are done (any one, with `any`); a stage without objectives waits for advance().
// - Objectives, separated by ';': "collect <item> [n]" (the players hold n; counted again when
//   items are picked up), "defeat <enemy or any> [n]", "talk <npc record>", "interact <Name or
//   interactable kind>", "flag <world flag>", "custom <name>" (completeObjective(), from Lua
//   or Ink). A '"text"' after one replaces the line the journal and HUD show for it.
// - Rewards, separated by ',': "<item> [n]" (currencies go to the purse), "xp <n>",
//   "flag <key>", given to the first player.
//
// Tracking is event-driven: the tracker listens to the scene's PickedUp, EnemyDefeated, Talked
// and Interacted events and to world-state changes; nothing polls. All progress lives in the
// world state, so it saves and loads with it and Ink reads it: quest.<id>.state ("active",
// "completed", "failed"), quest.<id>.stage (1 for the first stage; stages + 1 once completed;
// Ink's quest__<id>__stage), quest.<id>.at (the stage name), quest.<id>.o<k> (objective k's
// count), quest.<id>.order (start order) and quests.tracked (the tracked quest).

#include "sim/data/records.hpp"

#include <entt/entity/entity.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace obskur::scene {
class Scene;
}

namespace obskur::rpg {

class ItemLibrary;
class WorldState;
struct EnemyDefeated;
struct Interacted;
struct PickedUp;
struct Talked;
struct WorldStateChanged;

struct QuestDef {
    std::string id;
    std::string name;        // a string key or text
    std::string description; // the journal's summary
    std::string stages;      // stage names in order, separated by ','
    std::string rewards;     // given on completion
};
OBSKUR_RECORD(QuestDef, id, name, description, stages, rewards)

struct QuestStageDef {
    std::string id; // "<quest>.<stage>"
    std::string description;
    std::string objectives; // separated by ';'
    std::string rewards;    // given when the stage ends
    std::string next;       // empty: the following stage; "complete", "fail" or a stage name
    bool any = false;       // one objective is enough
};
OBSKUR_RECORD(QuestStageDef, id, description, objectives, rewards, next, any)

void registerQuestRecords(data::Records& records); // folders "quests" and "quest_stages"

enum class ObjectiveKind { Collect, Defeat, Talk, Interact, Flag, Custom };

struct Objective {
    ObjectiveKind kind = ObjectiveKind::Custom;
    std::string target;
    int count = 1;
    std::string text; // the journal line; generated when the spec has none
};
std::optional<Objective> parseObjective(std::string_view spec, std::string* error = nullptr);
// Objectives separated by ';'; bad ones are left out with a message each.
std::vector<Objective> parseObjectives(std::string_view list,
                                       std::vector<std::string>* errors = nullptr);

struct Reward {
    enum class Kind { Item, Experience, Flag } kind = Kind::Item;
    std::string target; // the item or flag
    std::int64_t amount = 1;
};
std::vector<Reward> parseRewards(std::string_view list, std::vector<std::string>* errors = nullptr);

enum class QuestState { Inactive, Active, Completed, Failed };
std::string_view questStateName(QuestState state);

// Events (Scene::events()).
struct QuestStarted {
    std::string quest;
};
struct QuestStageChanged {
    std::string quest;
    std::string stage;
    int index = 1; // 1 for the first stage
};
struct QuestObjectiveProgress {
    std::string quest;
    int objective = 0;
    int count = 0;
    int needed = 1;
};
struct QuestCompleted {
    std::string quest;
};
struct QuestFailed {
    std::string quest;
};

struct QuestRewardContext {
    std::shared_ptr<const ItemLibrary> items; // for item rewards
    std::function<void(entt::entity, std::int64_t)> grantExperience;
};

class QuestTracker {
public:
    QuestTracker(const data::Records& records, WorldState& world);
    ~QuestTracker();
    QuestTracker(const QuestTracker&) = delete;
    QuestTracker& operator=(const QuestTracker&) = delete;

    // Listens to a scene's events (and sends the quest events there) until detach().
    void attach(scene::Scene& scene);
    void detach();
    void setRewards(QuestRewardContext context) { rewards_ = std::move(context); }

    static std::vector<std::string> stageNames(const QuestDef& def);
    bool start(std::string_view quest); // false: unknown, or started before
    bool advance(std::string_view quest); // ends the current stage as if its objectives were done
    bool setStage(std::string_view quest, std::string_view stage); // jumps; starts if needed
    bool fail(std::string_view quest);
    // Absolute deadlines in world hours survive map changes and saves.
    bool setDeadline(std::string_view quest, double hoursFromNow);
    void expireDeadlines();
    bool completeObjective(std::string_view quest, std::string_view custom);
    // Counts collect and flag objectives of every active quest again (after a load).
    void refresh();

    QuestState state(std::string_view quest) const;
    int stageIndex(std::string_view quest) const; // 0 before it starts
    std::string stage(std::string_view quest) const;
    int progress(std::string_view quest, int objective) const;

    struct ObjectiveView {
        std::string text;
        int count = 0;
        int needed = 1;
        bool done = false;
    };
    struct QuestView {
        std::string id;
        std::string name;
        std::string description; // the stage's when it has one, else the quest's
        QuestState state = QuestState::Inactive;
        int stageIndex = 0;
        std::string stage;
        std::vector<ObjectiveView> objectives; // the current stage's
    };
    std::optional<QuestView> view(std::string_view quest) const;
    // Started quests: active ones first, then completed, then failed, each in start order.
    std::vector<QuestView> journal() const;

    std::string tracked() const;
    void track(std::string_view quest); // empty: none

    // Problems met in records (bad objectives, unknown stages), logged once each.
    const std::vector<std::string>& issues() const { return issues_; }

private:
    const QuestDef* def(std::string_view quest) const;
    const QuestStageDef* stageDef(std::string_view quest, std::string_view stage) const;
    std::vector<Objective> objectives(std::string_view quest) const;
    std::string key(std::string_view quest, std::string_view what) const;
    void enter(std::string_view quest, int index);
    void finishStage(std::string_view quest);
    void complete(std::string_view quest);
    void bump(std::string_view quest, int objective, int count, bool absolute);
    void checkStage(std::string_view quest);
    void give(std::string_view list);
    entt::entity firstPlayer() const;
    int held(std::string_view item) const;
    std::vector<std::string> activeQuests() const;
    void issue(std::string message) const;
    template <class Event>
    void send(Event event);

    void onPickedUp(const PickedUp& e);
    void onDefeated(const EnemyDefeated& e);
    void onTalked(const Talked& e);
    void onInteracted(const Interacted& e);
    void onWorld(const WorldStateChanged& e);
    void match(ObjectiveKind kind, std::string_view target, const std::string* alt = nullptr);

    const data::Records& records_;
    WorldState& world_;
    scene::Scene* scene_ = nullptr;
    QuestRewardContext rewards_;
    std::uint64_t listener_ = 0;
    bool updating_ = false; // writing quest keys: the world listener ignores them
    mutable std::vector<std::string> issues_;
};

} // namespace obskur::rpg
