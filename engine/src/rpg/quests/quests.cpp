#include "rpg/quests/quests.hpp"

#include "core/log.hpp"
#include "rpg/actors/controller.hpp"
#include "rpg/ai/enemies.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/items/items.hpp"
#include "rpg/state/world_state.hpp"
#include "sim/scene/components.hpp"
#include "sim/scene/scene.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <variant>

namespace obskur::rpg {
namespace {

constexpr std::string_view kDeadline = "quests.deadline.";

std::string deadlineKey(std::string_view id) {
    return std::string(kDeadline) + std::string(id);
}

double clockHours(const WorldState& world) {
    return double(world.integer("clock.day")) * 24.0 + world.hour().value_or(0.0);
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\n')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return s;
}

std::vector<std::string_view> split(std::string_view s, char sep) {
    std::vector<std::string_view> out;
    while (true) {
        const std::size_t at = s.find(sep);
        if (const auto part = trim(s.substr(0, at)); !part.empty()) out.push_back(part);
        if (at == std::string_view::npos) break;
        s.remove_prefix(at + 1);
    }
    return out;
}

std::vector<std::string_view> words(std::string_view s) {
    std::vector<std::string_view> out;
    while (true) {
        s = trim(s);
        if (s.empty()) break;
        const std::size_t at = s.find_first_of(" \t");
        out.push_back(s.substr(0, at));
        if (at == std::string_view::npos) break;
        s.remove_prefix(at);
    }
    return out;
}

std::optional<std::int64_t> integer(std::string_view s) {
    std::int64_t v = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || end != s.data() + s.size()) return std::nullopt;
    return v;
}

constexpr std::string_view kComplete = "complete";
constexpr std::string_view kFail = "fail";

} // namespace

void registerQuestRecords(data::Records& records) {
    records.registerType<QuestDef>("quests");
    records.registerType<QuestStageDef>("quest_stages");
}

std::optional<Objective> parseObjective(std::string_view spec, std::string* error) {
    const auto fail = [&](std::string message) -> std::optional<Objective> {
        if (error != nullptr) *error = std::move(message);
        return std::nullopt;
    };
    spec = trim(spec);
    Objective o;
    // A quoted text at the end replaces the generated line.
    if (const std::size_t q = spec.find('"'); q != std::string_view::npos) {
        const std::size_t end = spec.rfind('"');
        if (end == q) return fail("objective '" + std::string(spec) + "': unclosed quote");
        o.text = std::string(spec.substr(q + 1, end - q - 1));
        spec = trim(spec.substr(0, q));
    }
    const auto w = words(spec);
    if (w.empty()) return fail("empty objective");
    const std::string_view kind = w[0];
    if (kind == "collect") {
        o.kind = ObjectiveKind::Collect;
    } else if (kind == "defeat") {
        o.kind = ObjectiveKind::Defeat;
    } else if (kind == "talk") {
        o.kind = ObjectiveKind::Talk;
    } else if (kind == "interact") {
        o.kind = ObjectiveKind::Interact;
    } else if (kind == "flag") {
        o.kind = ObjectiveKind::Flag;
    } else if (kind == "custom") {
        o.kind = ObjectiveKind::Custom;
    } else {
        return fail("objective '" + std::string(spec) + "': unknown kind " + std::string(kind));
    }
    if (w.size() < 2) return fail("objective '" + std::string(spec) + "' names no target");
    o.target = std::string(w[1]);
    if (w.size() > 2) {
        const auto n = integer(w[2]);
        const bool counted = o.kind == ObjectiveKind::Collect || o.kind == ObjectiveKind::Defeat;
        if (!n || *n < 1 || !counted || w.size() > 3) {
            return fail("objective '" + std::string(spec) + "': bad count");
        }
        o.count = static_cast<int>(std::min<std::int64_t>(*n, std::numeric_limits<int>::max()));
    }
    if (o.text.empty()) {
        const std::string n = o.count > 1 ? std::to_string(o.count) + " " : std::string();
        switch (o.kind) {
        case ObjectiveKind::Collect:
            o.text = "Collect " + n + o.target;
            break;
        case ObjectiveKind::Defeat:
            o.text = "Defeat " + n + (o.target == "any" ? std::string("enemies") : o.target);
            break;
        case ObjectiveKind::Talk:
            o.text = "Talk to " + o.target;
            break;
        case ObjectiveKind::Interact:
            o.text = "Use " + o.target;
            break;
        case ObjectiveKind::Flag:
        case ObjectiveKind::Custom:
            o.text = o.target;
            break;
        }
    }
    return o;
}

std::vector<Objective> parseObjectives(std::string_view list, std::vector<std::string>* errors) {
    std::vector<Objective> out;
    for (const std::string_view spec : split(list, ';')) {
        std::string error;
        if (auto o = parseObjective(spec, &error)) {
            out.push_back(std::move(*o));
        } else if (errors != nullptr) {
            errors->push_back(std::move(error));
        }
    }
    return out;
}

std::vector<Reward> parseRewards(std::string_view list, std::vector<std::string>* errors) {
    std::vector<Reward> out;
    for (const std::string_view spec : split(list, ',')) {
        const auto w = words(spec);
        Reward r;
        bool ok = !w.empty() && w.size() <= 2;
        if (ok && w[0] == "xp") {
            r.kind = Reward::Kind::Experience;
            const auto n = w.size() == 2 ? integer(w[1]) : std::nullopt;
            ok = n.has_value() && *n > 0;
            if (ok) r.amount = *n;
        } else if (ok && w[0] == "flag") {
            r.kind = Reward::Kind::Flag;
            ok = w.size() == 2;
            if (ok) r.target = std::string(w[1]);
        } else if (ok) {
            r.target = std::string(w[0]);
            if (w.size() == 2) {
                const auto n = integer(w[1]);
                ok = n.has_value() && *n > 0;
                if (ok) r.amount = *n;
            }
        }
        if (ok) {
            out.push_back(std::move(r));
        } else if (errors != nullptr) {
            errors->push_back("reward '" + std::string(spec) + "' is not <item> [n], xp <n> or " +
                              "flag <key>");
        }
    }
    return out;
}

std::string_view questStateName(QuestState state) {
    switch (state) {
    case QuestState::Inactive:
        return "";
    case QuestState::Active:
        return "active";
    case QuestState::Completed:
        return "completed";
    case QuestState::Failed:
        return "failed";
    }
    return "";
}

QuestTracker::QuestTracker(const data::Records& records, WorldState& world)
    : records_(records), world_(world) {
    listener_ = world_.listen([this](const WorldStateChanged& e) { onWorld(e); });
}

QuestTracker::~QuestTracker() {
    detach();
    world_.unlisten(listener_);
}

void QuestTracker::attach(scene::Scene& scene) {
    detach();
    scene_ = &scene;
    auto& events = scene.events();
    events.sink<PickedUp>().connect<&QuestTracker::onPickedUp>(*this);
    events.sink<EnemyDefeated>().connect<&QuestTracker::onDefeated>(*this);
    events.sink<Talked>().connect<&QuestTracker::onTalked>(*this);
    events.sink<Interacted>().connect<&QuestTracker::onInteracted>(*this);
    // The events it sends get their queues now: entt's dispatcher must not grow its table of
    // queues while it delivers (a send from a handler would use freed memory).
    (void)events.sink<QuestStarted>();
    (void)events.sink<QuestStageChanged>();
    (void)events.sink<QuestObjectiveProgress>();
    (void)events.sink<QuestCompleted>();
    (void)events.sink<QuestFailed>();
}

void QuestTracker::detach() {
    if (scene_ == nullptr) return;
    auto& events = scene_->events();
    events.sink<PickedUp>().disconnect<&QuestTracker::onPickedUp>(*this);
    events.sink<EnemyDefeated>().disconnect<&QuestTracker::onDefeated>(*this);
    events.sink<Talked>().disconnect<&QuestTracker::onTalked>(*this);
    events.sink<Interacted>().disconnect<&QuestTracker::onInteracted>(*this);
    scene_ = nullptr;
}

template <class Event>
void QuestTracker::send(Event event) {
    if (scene_ != nullptr) scene_->events().enqueue(std::move(event));
}

void QuestTracker::issue(std::string message) const {
    if (std::find(issues_.begin(), issues_.end(), message) != issues_.end()) return;
    log::warn("quests: {}", message);
    issues_.push_back(std::move(message));
}

const QuestDef* QuestTracker::def(std::string_view quest) const {
    return quest.empty() ? nullptr : records_.find<QuestDef>(quest);
}

const QuestStageDef* QuestTracker::stageDef(std::string_view quest, std::string_view stage) const {
    if (stage.empty()) return nullptr;
    return records_.find<QuestStageDef>(std::string(quest) + "." + std::string(stage));
}

std::vector<std::string> QuestTracker::stageNames(const QuestDef& d) {
    std::vector<std::string> out;
    for (const std::string_view s : split(d.stages, ',')) out.emplace_back(s);
    return out;
}

std::string QuestTracker::key(std::string_view quest, std::string_view what) const {
    return "quest." + std::string(quest) + "." + std::string(what);
}

std::vector<Objective> QuestTracker::objectives(std::string_view quest) const {
    const QuestStageDef* s = stageDef(quest, stage(quest));
    if (s == nullptr) return {};
    std::vector<std::string> errors;
    auto out = parseObjectives(s->objectives, &errors);
    for (const std::string& e : errors) issue(s->id + ": " + e);
    return out;
}

QuestState QuestTracker::state(std::string_view quest) const {
    const std::string s = world_.text(key(quest, "state"));
    if (s == "active") return QuestState::Active;
    if (s == "completed") return QuestState::Completed;
    if (s == "failed") return QuestState::Failed;
    return QuestState::Inactive;
}

int QuestTracker::stageIndex(std::string_view quest) const {
    return static_cast<int>(world_.integer(key(quest, "stage")));
}

std::string QuestTracker::stage(std::string_view quest) const {
    return world_.text(key(quest, "at"));
}

int QuestTracker::progress(std::string_view quest, int objective) const {
    return static_cast<int>(world_.integer(key(quest, "o" + std::to_string(objective))));
}

std::vector<std::string> QuestTracker::activeQuests() const {
    std::vector<std::string> out;
    for (const auto& [k, v] : world_.values()) {
        constexpr std::string_view suffix = ".state";
        if (!k.starts_with("quest.") || !k.ends_with(suffix)) continue;
        const std::string_view id = std::string_view(k).substr(6, k.size() - 6 - suffix.size());
        if (std::holds_alternative<std::string>(v) && std::get<std::string>(v) == "active") {
            out.emplace_back(id);
        }
    }
    return out;
}

entt::entity QuestTracker::firstPlayer() const {
    if (scene_ == nullptr) return entt::null;
    entt::entity first = entt::null;
    for (const entt::entity e : scene_->registry().view<PlayerController>()) {
        if (first == entt::null || e < first) first = e;
    }
    return first;
}

int QuestTracker::held(std::string_view item) const {
    if (scene_ == nullptr) return 0;
    auto& reg = scene_->registry();
    int n = 0;
    for (const entt::entity e : reg.view<PlayerController, Inventory>()) {
        const int heldByActor = reg.get<Inventory>(e).count(item);
        if (heldByActor > std::numeric_limits<int>::max() - n)
            return std::numeric_limits<int>::max();
        n += heldByActor;
    }
    return n;
}

void QuestTracker::give(std::string_view list) {
    std::vector<std::string> errors;
    const auto rewards = parseRewards(list, &errors);
    for (const std::string& e : errors) issue(e);
    const entt::entity player = firstPlayer();
    for (const Reward& r : rewards) {
        switch (r.kind) {
        case Reward::Kind::Flag:
            world_.setFlag(r.target, true);
            break;
        case Reward::Kind::Experience:
            if (rewards_.grantExperience && player != entt::null) {
                rewards_.grantExperience(player, r.amount);
            }
            break;
        case Reward::Kind::Item: {
            auto* inv =
                player != entt::null ? scene_->registry().try_get<Inventory>(player) : nullptr;
            if (inv == nullptr || !rewards_.items) {
                issue("reward " + r.target + ": no player inventory or item library");
                break;
            }
            const int count = static_cast<int>(std::min<std::int64_t>(r.amount, 1'000'000));
            const int credited = count - inv->add(*rewards_.items, r.target, count);
            if (credited < r.amount)
                issue("reward " + r.target + ": credited " + std::to_string(credited) + " of " +
                      std::to_string(r.amount));
            if (credited > 0)
                send(PickedUp{.collector = player, .item = r.target, .count = credited});
            break;
        }
        }
    }
}

bool QuestTracker::start(std::string_view quest) {
    const QuestDef* d = def(quest);
    if (d == nullptr) {
        issue("no quest " + std::string(quest));
        return false;
    }
    if (state(quest) != QuestState::Inactive) return false;
    if (stageNames(*d).empty()) {
        issue(std::string(quest) + " has no stages");
        return false;
    }
    {
        updating_ = true;
        world_.set(key(quest, "state"), std::string("active"));
        world_.set(key(quest, "order"), world_.add("quests.started"));
        updating_ = false;
    }
    send(QuestStarted{.quest = std::string(quest)});
    if (tracked().empty()) track(quest);
    enter(quest, 1);
    return true;
}

void QuestTracker::enter(std::string_view quest, int index) {
    const QuestDef* d = def(quest);
    if (d == nullptr) return;
    const auto names = stageNames(*d);
    if (index < 1 || index > static_cast<int>(names.size())) return;
    const std::string& name = names[static_cast<std::size_t>(index - 1)];
    if (stageDef(quest, name) == nullptr)
        issue("no stage record " + std::string(quest) + "." + name);
    updating_ = true;
    world_.set(key(quest, "stage"), std::int64_t{index});
    world_.set(key(quest, "at"), name);
    for (int k = 0; k < 16; ++k) {
        const std::string o = key(quest, "o" + std::to_string(k));
        if (world_.get(o)) world_.erase(o);
    }
    updating_ = false;
    send(QuestStageChanged{.quest = std::string(quest), .stage = name, .index = index});
    checkStage(quest);
}

void QuestTracker::bump(std::string_view quest, int objective, int count, bool absolute) {
    const auto list = objectives(quest);
    if (objective < 0 || objective >= static_cast<int>(list.size())) return;
    const int needed = list[static_cast<std::size_t>(objective)].count;
    const int before = progress(quest, objective);
    const int after = std::clamp(absolute ? count : before + count, 0, needed);
    if (after == before) return;
    updating_ = true;
    world_.set(key(quest, "o" + std::to_string(objective)), std::int64_t{after});
    updating_ = false;
    send(QuestObjectiveProgress{
        .quest = std::string(quest), .objective = objective, .count = after, .needed = needed});
}

void QuestTracker::checkStage(std::string_view quest) {
    if (state(quest) != QuestState::Active) return;
    const QuestStageDef* s = stageDef(quest, stage(quest));
    const auto list = objectives(quest);
    // State-based objectives count what holds now.
    for (std::size_t i = 0; i < list.size(); ++i) {
        const Objective& o = list[i];
        if (o.kind == ObjectiveKind::Collect) {
            bump(quest, static_cast<int>(i), held(o.target), true);
        } else if (o.kind == ObjectiveKind::Flag) {
            bump(quest, static_cast<int>(i), world_.flag(o.target) ? 1 : 0, true);
        }
    }
    if (list.empty()) return; // waits for advance()
    int done = 0;
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (progress(quest, static_cast<int>(i)) >= list[i].count) ++done;
    }
    const bool any = s != nullptr && s->any;
    if (any ? done > 0 : done == static_cast<int>(list.size())) finishStage(quest);
}

void QuestTracker::finishStage(std::string_view quest) {
    const QuestDef* d = def(quest);
    if (d == nullptr || state(quest) != QuestState::Active) return;
    const std::string current = stage(quest);
    const QuestStageDef* s = stageDef(quest, current);
    if (s != nullptr && !s->rewards.empty()) give(s->rewards);
    const std::string next = s != nullptr ? s->next : std::string();
    const auto names = stageNames(*d);
    if (next == kFail) {
        fail(quest);
        return;
    }
    int index = stageIndex(quest) + 1;
    if (!next.empty() && next != kComplete) {
        const auto it = std::find(names.begin(), names.end(), next);
        if (it == names.end()) {
            issue(s->id + ": next stage " + next + " is not one of the quest's stages");
        } else {
            index = static_cast<int>(it - names.begin()) + 1;
        }
    }
    if (next == kComplete || index > static_cast<int>(names.size())) {
        complete(quest);
    } else {
        enter(quest, index);
    }
}

void QuestTracker::complete(std::string_view quest) {
    const QuestDef* d = def(quest);
    updating_ = true;
    world_.set(key(quest, "state"), std::string("completed"));
    world_.erase(deadlineKey(quest));
    world_.set(key(quest, "stage"),
               std::int64_t{d != nullptr ? static_cast<std::int64_t>(stageNames(*d).size()) + 1
                                         : stageIndex(quest) + 1});
    updating_ = false;
    if (d != nullptr && !d->rewards.empty()) give(d->rewards);
    send(QuestCompleted{.quest = std::string(quest)});
    if (tracked() == quest) {
        const auto active = activeQuests();
        track(active.empty() ? std::string_view() : std::string_view(active.front()));
    }
}

bool QuestTracker::advance(std::string_view quest) {
    if (state(quest) != QuestState::Active) return false;
    finishStage(quest);
    return true;
}

bool QuestTracker::setStage(std::string_view quest, std::string_view name) {
    const QuestDef* d = def(quest);
    if (d == nullptr) return false;
    const auto names = stageNames(*d);
    const auto it = std::find(names.begin(), names.end(), name);
    if (it == names.end()) return false;
    if (state(quest) == QuestState::Inactive && !start(quest)) return false;
    if (state(quest) != QuestState::Active) return false;
    enter(quest, static_cast<int>(it - names.begin()) + 1);
    return true;
}

bool QuestTracker::setDeadline(std::string_view quest, double hoursFromNow) {
    if (!world_.hour() || state(quest) != QuestState::Active || !(hoursFromNow > 0)) return false;
    const double now = clockHours(world_);
    const double due = now + hoursFromNow;
    if (!std::isfinite(due) || due <= now) return false;
    world_.set(deadlineKey(quest), due);
    return true;
}

void QuestTracker::expireDeadlines() {
    if (!world_.hour()) return;
    const auto& values = world_.values();
    auto it = values.lower_bound(kDeadline);
    if (it == values.end() || !it->first.starts_with(kDeadline)) return;
    const double now = clockHours(world_);
    std::vector<std::string> due;
    for (; it != values.end() && it->first.starts_with(kDeadline); ++it) {
        if (const auto* at = std::get_if<double>(&it->second); at && *at <= now)
            due.push_back(it->first.substr(kDeadline.size()));
    }
    // Event listeners may mutate the world or extend a later quest.
    for (const auto& id : due) {
        const auto keyName = deadlineKey(id);
        if (world_.get(keyName) && world_.number(keyName) <= now && !fail(id))
            world_.erase(keyName);
    }
}

bool QuestTracker::fail(std::string_view quest) {
    if (state(quest) != QuestState::Active) return false;
    updating_ = true;
    world_.set(key(quest, "state"), std::string("failed"));
    world_.erase(deadlineKey(quest));
    updating_ = false;
    send(QuestFailed{.quest = std::string(quest)});
    if (tracked() == quest) {
        const auto active = activeQuests();
        track(active.empty() ? std::string_view() : std::string_view(active.front()));
    }
    return true;
}

bool QuestTracker::completeObjective(std::string_view quest, std::string_view custom) {
    if (state(quest) != QuestState::Active) return false;
    const auto list = objectives(quest);
    bool hit = false;
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].kind == ObjectiveKind::Custom && list[i].target == custom) {
            bump(quest, static_cast<int>(i), list[i].count, true);
            hit = true;
        }
    }
    if (hit) checkStage(quest);
    return hit;
}

void QuestTracker::refresh() {
    for (const std::string& q : activeQuests()) checkStage(q);
}

void QuestTracker::match(ObjectiveKind kind, std::string_view target, const std::string* alt) {
    for (const std::string& q : activeQuests()) {
        const auto list = objectives(q);
        bool hit = false;
        for (std::size_t i = 0; i < list.size(); ++i) {
            const Objective& o = list[i];
            if (o.kind != kind) continue;
            const bool matches = o.target == target || (alt != nullptr && o.target == *alt) ||
                                 (kind == ObjectiveKind::Defeat && o.target == "any");
            if (!matches) continue;
            bump(q, static_cast<int>(i), 1, false);
            hit = true;
        }
        if (hit) checkStage(q);
    }
}

void QuestTracker::onPickedUp(const PickedUp&) {
    refresh();
}

void QuestTracker::onDefeated(const EnemyDefeated& e) {
    match(ObjectiveKind::Defeat, e.enemy);
}

void QuestTracker::onTalked(const Talked& e) {
    match(ObjectiveKind::Talk, e.def);
}

void QuestTracker::onInteracted(const Interacted& e) {
    std::string name;
    if (scene_ != nullptr && scene_->registry().valid(e.target)) {
        if (const auto* n = scene_->registry().try_get<scene::Name>(e.target)) name = n->name;
    }
    match(ObjectiveKind::Interact, e.kind, name.empty() ? nullptr : &name);
}

void QuestTracker::onWorld(const WorldStateChanged& e) {
    if (updating_ || e.key.starts_with("quest.") || e.key.starts_with("quests.")) return;
    if (!std::holds_alternative<bool>(e.after)) return;
    for (const std::string& q : activeQuests()) {
        for (const Objective& o : objectives(q)) {
            if (o.kind == ObjectiveKind::Flag && o.target == e.key) {
                checkStage(q);
                break;
            }
        }
    }
}

std::optional<QuestTracker::QuestView> QuestTracker::view(std::string_view quest) const {
    const QuestDef* d = def(quest);
    if (d == nullptr) return std::nullopt;
    QuestView v;
    v.id = d->id;
    v.name = d->name.empty() ? d->id : d->name;
    v.state = state(quest);
    v.stageIndex = stageIndex(quest);
    v.stage = stage(quest);
    const QuestStageDef* s = stageDef(quest, v.stage);
    v.description = s != nullptr && !s->description.empty() ? s->description : d->description;
    if (v.state == QuestState::Active) {
        const auto list = objectives(quest);
        for (std::size_t i = 0; i < list.size(); ++i) {
            const int n = progress(quest, static_cast<int>(i));
            v.objectives.push_back({.text = list[i].text,
                                    .count = n,
                                    .needed = list[i].count,
                                    .done = n >= list[i].count});
        }
    }
    return v;
}

std::vector<QuestTracker::QuestView> QuestTracker::journal() const {
    struct Entry {
        int rank;
        std::int64_t order;
        std::string id;
    };
    std::vector<Entry> entries;
    for (const auto& [k, v] : world_.values()) {
        constexpr std::string_view suffix = ".state";
        if (!k.starts_with("quest.") || !k.ends_with(suffix)) continue;
        const std::string id(std::string_view(k).substr(6, k.size() - 6 - suffix.size()));
        const QuestState s = state(id);
        if (s == QuestState::Inactive || def(id) == nullptr) continue;
        const int rank = s == QuestState::Active ? 0 : s == QuestState::Completed ? 1 : 2;
        entries.push_back({rank, world_.integer(key(id, "order")), id});
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.rank != b.rank ? a.rank < b.rank : a.order < b.order;
    });
    std::vector<QuestView> out;
    for (const Entry& e : entries) {
        if (auto v = view(e.id)) out.push_back(std::move(*v));
    }
    return out;
}

std::string QuestTracker::tracked() const {
    return world_.text("quests.tracked");
}

void QuestTracker::track(std::string_view quest) {
    updating_ = true;
    if (quest.empty()) {
        world_.erase("quests.tracked");
    } else {
        world_.set("quests.tracked", std::string(quest));
    }
    updating_ = false;
}

} // namespace obskur::rpg
