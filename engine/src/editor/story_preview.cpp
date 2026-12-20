#include "editor/quest_flow.hpp"

#include "rpg/actors/controller.hpp"
#include "rpg/dialogue/ink.hpp"
#include "rpg/dialogue/npc.hpp"
#include "rpg/items/items.hpp"
#include "rpg/quests/quests.hpp"
#include "sim/assets/vfs.hpp"
#include "sim/data/record_db.hpp"
#include "sim/data/strings.hpp"
#include "sim/scene/scene.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <variant>

namespace obskur::editor {
namespace {
using Json = nlohmann::json;
using Value = rpg::InkValue;
using Args = std::span<const Value>;
constexpr std::size_t maxLines = 512, maxChoices = 64;
std::string text(const Value& value) {
    auto* s = std::get_if<std::string>(&value);
    return s ? *s : std::string{};
}
bool truthy(const Value& value) {
    if (auto* s = std::get_if<std::string>(&value)) return !s->empty();
    if (auto* b = std::get_if<bool>(&value)) return *b;
    if (auto* n = std::get_if<double>(&value)) return *n != 0;
    return std::get<std::int64_t>(value) != 0;
}
std::optional<Value> scalar(const Json& value) {
    if (value.is_boolean()) return Value{value.get<bool>()};
    if (value.is_string()) return Value{value.get<std::string>()};
    if (value.is_number_float() &&
        std::abs(value.get<double>()) <= std::numeric_limits<float>::max())
        return Value{value.get<double>()};
    if (value.is_number_unsigned() &&
        value.get<std::uint64_t>() > std::numeric_limits<std::int32_t>::max())
        return {};
    if (value.is_number_integer() && value >= std::numeric_limits<std::int32_t>::min() &&
        value <= std::numeric_limits<std::int32_t>::max())
        return Value{value.get<std::int64_t>()};
    return {};
}
} // namespace

struct StoryPreview::Run {
    data::Records records;
    data::Strings strings;
    rpg::WorldState world;
    scene::Scene scene;
    rpg::QuestTracker quests;
    std::shared_ptr<const rpg::ItemLibrary> items;
    rpg::Inventory* bag = nullptr;
    std::vector<std::string> effects;
    std::string speaker;
    std::unique_ptr<rpg::InkRunner> runner;

    explicit Run(data::Records draft) : records(std::move(draft)), quests(records, world) {}

    std::string local(std::string_view input) const {
        if (input.starts_with("@@")) return std::string(input.substr(1));
        return isKeyRef(input) ? strings.tr(input.substr(1)) : std::string(input);
    }

    std::string prepare(const assets::Vfs& files, const StorySample& sample) {
        const auto* npc = records.find<rpg::NpcDef>(sample.npc);
        if (!npc || npc->story.empty()) return "Choose an NPC with a compiled story";
        if (!npc->story.ends_with(".ink.json")) return "Choose an exported .ink.json story";
        const auto json = files.readText(npc->story);
        if (!json) return "Cannot read " + npc->story;
        std::string error;
        auto story = rpg::InkStory::fromJson(*json, &error);
        if (!story) return error;
        const auto& knot = sample.knot.empty() ? npc->knot : sample.knot;
        speaker = npc->id;
        strings.load(files);
        if (!sample.locale.empty() && !strings.setLocale(sample.locale))
            return "Unknown locale " + sample.locale;
        auto fields = Json::parse(sample.world, nullptr, false);
        if (!fields.is_object()) return "Sample world must be a JSON object";
        for (auto& id : records.ids<rpg::QuestDef>()) {
            auto flow = inspectQuest(records, id);
            if (flow.cycle || flow.stages.size() > 128)
                return "Check cyclic or long quest " + id + " before preview";
        }
        std::vector<std::string> errors;
        auto library = rpg::ItemLibrary::fromRecords(records, nullptr, nullptr, &errors);
        if (!library) return errors.empty() ? "Invalid item records" : errors.front();
        items = std::make_shared<rpg::ItemLibrary>(std::move(*library));
        auto player = scene.spawn({0, 0, 0});
        scene.registry().emplace<rpg::PlayerController>(player);
        bag = &scene.registry().emplace<rpg::Inventory>(player);
        for (auto& [key, v] : fields.items()) {
            if (key.starts_with("item.")) {
                const auto item = key.substr(5);
                if (!v.is_number_integer() || v < 1 || v > 1000000 || !items->item(item) ||
                    bag->add(*items, item, v.get<int>()) != 0)
                    return "Invalid sample item " + item;
            } else {
                auto value = scalar(v);
                if (!value || key.empty()) return "Expected a scalar world value for " + key;
                world.set(key, *value);
            }
        }
        quests.attach(scene);
        quests.setRewards({items, [this](entt::entity, std::int64_t amount) {
                               effects.push_back("Grant XP " + std::to_string(amount));
                           }});
        runner = std::make_unique<rpg::InkRunner>(story);
        if (!knot.empty() && !runner->jump(knot)) return "Unknown knot " + knot;
        static const std::set<std::string, std::less<>> supported{
            "has_item",    "give_item",     "take_item",         "gold",
            "flag",        "set_flag",      "play_sfx",          "open_shop",
            "start_quest", "advance_quest", "complete_objective"};
        for (auto& name : story->externals()) {
            if (!supported.contains(name)) return "Custom external requires the game: " + name;
            runner->bind(name, [this, name](Args args) { return invoke(name, args); });
        }
        for (const auto& name : story->variables()) {
            const auto key = rpg::inkNameToKey(name);
            if (const auto value = world.get(key); value && !runner->set(name, *value))
                return "Wrong type for " + key;
        }
        runner->bindWorldState(world);
        return {};
    }

    std::optional<Value> invoke(std::string_view call, Args args) {
        const auto key = args.empty() ? std::string{} : text(args.front());
        if (call == "gold") return Value{std::int64_t(bag->count("gold"))};
        if (key.empty()) return Value{false};
        if (call == "flag") return Value{world.flag(key)};
        if (call == "set_flag") {
            world.setFlag(key, args.size() < 2 || truthy(args[1]));
            return {};
        }
        if (call == "has_item" || call == "give_item" || call == "take_item") {
            double n = 1;
            if (args.size() > 1) {
                if (auto* number = std::get_if<double>(&args[1]))
                    n = *number;
                else if (auto* count = std::get_if<std::int64_t>(&args[1]))
                    n = static_cast<double>(*count);
                else
                    return Value{false};
            }
            if (!(n >= 1 && n <= 1000000)) return Value{false};
            const auto count = static_cast<int>(n);
            if (call == "has_item") return Value{bag->has(key, count)};
            if (call == "give_item") {
                if (!items->item(key)) return Value{false};
                auto left = bag->add(*items, key, count);
                quests.refresh();
                return Value{left == 0};
            }
            if (!bag->has(key, count)) return Value{false};
            bag->remove(key, count);
            quests.refresh();
            return Value{true};
        }
        if (call == "start_quest") return Value{quests.start(key)};
        if (call == "advance_quest") return Value{quests.advance(key)};
        if (call == "complete_objective")
            return Value{args.size() > 1 && quests.completeObjective(key, text(args[1]))};
        effects.push_back(std::string(call) + " " + key);
        return Value{call == "open_shop"};
    }

    std::string values() const {
        Json obj = Json::object();
        for (const auto& [key, value] : world.values())
            std::visit([&](const auto& v) { obj[key] = v; }, value);
        for (const auto& id : records.ids<rpg::ItemDef>())
            if (int count = bag->count(id); count > 0) obj["item." + id] = count;
        return obj.dump(2);
    }
};

StoryPreview::StoryPreview() = default;
StoryPreview::~StoryPreview() = default;
void StoryPreview::clear() {
    run_.reset();
    view_ = {};
}

bool StoryPreview::start(data::RecordDb& db, const assets::Vfs& files, const StorySample& sample) {
    clear();
    auto records = db.snapshot();
    if (!records) {
        view_.error = "Fix database validation errors first";
        return false;
    }
    auto next = std::make_unique<Run>(std::move(*records));
    view_.error = next->prepare(files, sample);
    if (!view_.error.empty()) return false;
    run_ = std::move(next);
    return read();
}

bool StoryPreview::read() {
    auto& run = *run_;
    auto& runner = *run.runner;
    view_.choices.clear();
    while (runner.canContinue()) {
        if (view_.transcript.size() >= maxLines) {
            view_.error = "Preview line limit reached";
            return false;
        }
        auto line = runner.next();
        for (const auto& tag : line.tags) {
            auto [key, value] = rpg::splitTag(tag);
            if (key == "speaker") run.speaker = value;
            if (key == "sfx" || key == "cutscene") run.effects.push_back(tag);
        }
        auto* npc = run.records.find<rpg::NpcDef>(run.speaker);
        auto speaker = npc && !npc->name.empty() ? run.local(npc->name) : run.speaker;
        view_.transcript.push_back(speaker + "  " + run.local(line.text));
    }
    view_.error = runner.error();
    if (!view_.error.empty()) return false;
    for (const auto& choice : runner.choices()) view_.choices.push_back(run.local(choice.text));
    view_.values = run.values();
    view_.effects = run.effects;
    for (auto& issue : run.quests.issues()) view_.effects.push_back(issue);
    return true;
}

bool StoryPreview::choose(std::size_t index) {
    if (!run_ || index >= view_.choices.size() || !view_.error.empty()) return false;
    if (view_.history.size() >= maxChoices) {
        view_.choices.clear();
        view_.error = "Preview choice limit reached";
        return false;
    }
    if (!run_->runner->choose(index)) {
        view_.choices.clear();
        view_.error = "Choice failed " + run_->runner->error();
        return false;
    }
    view_.history.push_back(view_.choices[index]);
    return read();
}
} // namespace obskur::editor
